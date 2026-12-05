// Copyright @Cooker Dev

#include "Actors/MGC_GameStateBase.h"

#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

AMGC_GameStateBase::AMGC_GameStateBase()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AMGC_GameStateBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_GameStateBase, Room, COND_None);
	DOREPLIFETIME(AMGC_GameStateBase, bCountdownCanceled);
	DOREPLIFETIME_CONDITION_NOTIFY(AMGC_GameStateBase, RemainingSeconds, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION(AMGC_GameStateBase, bCountdownPaused, COND_None);
	DOREPLIFETIME_CONDITION_NOTIFY(AMGC_GameStateBase, MatchClock, COND_None, REPNOTIFY_Always);
}

void AMGC_GameStateBase::StartCountdown(int32 InSeconds)
{
	if (!HasAuthority()) return;

	if (InSeconds <= 0)
	{
		StopCountdown();
		return;
	}

	bCountdownCanceled = false;
	RemainingSeconds = InSeconds;
	PrevRemainingSeconds = InSeconds;
	bCountdownPaused = false;
	OnCountdownUpdated.Broadcast(RemainingSeconds);

	GetWorldTimerManager().SetTimer(CountdownTimerHandle, this, &AMGC_GameStateBase::HandleCountdownTick, 1.0f, true);
}

void AMGC_GameStateBase::StopCountdown()
{
	if (!HasAuthority()) return;

	GetWorldTimerManager().ClearTimer(CountdownTimerHandle);
	if (RemainingSeconds > 0)
	{
		bCountdownCanceled = true;
		RemainingSeconds = 0;
		OnCountdownUpdated.Broadcast(RemainingSeconds);
	}
	bCountdownPaused = false;
}

void AMGC_GameStateBase::SetCountdownPaused(bool bPaused)
{
	if (!HasAuthority()) return;
	bCountdownPaused = bPaused;
}

void AMGC_GameStateBase::HandleCountdownTick()
{
	if (!HasAuthority() || bCountdownPaused || RemainingSeconds <= 0) return;

	RemainingSeconds = FMath::Max(0, RemainingSeconds - 1);
	OnCountdownUpdated.Broadcast(RemainingSeconds);

	if (RemainingSeconds == 0)
	{
		bCountdownCanceled = false;
		GetWorldTimerManager().ClearTimer(CountdownTimerHandle);
		OnCountdownFinished.Broadcast();
	}
}

void AMGC_GameStateBase::OnRep_RemainingSeconds()
{
	const int32 Previous = PrevRemainingSeconds;
	PrevRemainingSeconds = RemainingSeconds;

	OnCountdownUpdated.Broadcast(RemainingSeconds);
	if (Previous > 0 && RemainingSeconds == 0 && !bCountdownCanceled)
	{
		OnCountdownFinished.Broadcast();
	}
}

void AMGC_GameStateBase::SyncMatchClock(float ServerMatchTime)
{
	if (!HasAuthority()) return;
	const int32 OldSec = FMath::FloorToInt(MatchClock);
	MatchClock = ServerMatchTime;
	if (const UWorld* World = GetWorld()) ClockRecvWorldTime = World->GetTimeSeconds();
	bClockReceived = true;
	const int32 NewSec = FMath::FloorToInt(MatchClock);
	if (NewSec != OldSec) OnMatchClockUpdated.Broadcast(NewSec);
}

void AMGC_GameStateBase::OnRep_MatchClock()
{
	if (const UWorld* World = GetWorld()) ClockRecvWorldTime = World->GetTimeSeconds();
	bClockReceived = true;
	OnMatchClockUpdated.Broadcast(FMath::FloorToInt(MatchClock));
}

float AMGC_GameStateBase::GetSyncedMatchTime() const
{
	if (HasAuthority()) return MatchClock;
	if (!bClockReceived) return 0.f;
	const UWorld* World = GetWorld();
	if (!World) return MatchClock;
	const float Elapsed = FMath::Max(World->GetTimeSeconds() - ClockRecvWorldTime, 0.f);
	return MatchClock + Elapsed;
}
