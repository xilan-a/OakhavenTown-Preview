// Copyright @Cooker Dev

#include "Actors/MGC_SDPlayerState.h"

#include "Net/UnrealNetwork.h"

AMGC_SDPlayerState::AMGC_SDPlayerState()
{
}

void AMGC_SDPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 安全铁律：身份/同伙名单/击杀冷却仅 OwnerOnly；幽灵与任务计数为公开信息
	DOREPLIFETIME_CONDITION(AMGC_SDPlayerState, SecretRole, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMGC_SDPlayerState, KnownImpostorSeats, COND_OwnerOnly);
	DOREPLIFETIME(AMGC_SDPlayerState, bGhost);
	DOREPLIFETIME_CONDITION(AMGC_SDPlayerState, KillCdRemaining, COND_OwnerOnly);
	DOREPLIFETIME(AMGC_SDPlayerState, CompletedTaskCount);
	DOREPLIFETIME_CONDITION(AMGC_SDPlayerState, PendingTaskStations, COND_OwnerOnly);
}

// ---------------- 服务端 setter（写完本机立即 OnRep 效果） ----------------

void AMGC_SDPlayerState::SetSecretRole(EMGC_SDRole InRole)
{
	if (!HasAuthority()) return;
	if (SecretRole != InRole)
	{
		SecretRole = InRole;
	}
	OnRep_SecretRole();
}

void AMGC_SDPlayerState::SetKnownImpostors(const TArray<int32>& InSeats)
{
	if (!HasAuthority()) return;
	KnownImpostorSeats = InSeats; // 船员席位传空数组（安全铁律）
}

void AMGC_SDPlayerState::SetGhost(bool bInGhost)
{
	if (!HasAuthority()) return;
	if (bGhost != bInGhost)
	{
		bGhost = bInGhost;
	}
	OnRep_Ghost();
}

void AMGC_SDPlayerState::SetKillCd(float InRemainingSeconds)
{
	if (!HasAuthority()) return;
	const float Clamped = FMath::Max(InRemainingSeconds, 0.f);
	if (!FMath::IsNearlyEqual(KillCdRemaining, Clamped))
	{
		KillCdRemaining = Clamped;
		OnRep_KillCdRemaining(); // 服务端本机立即生效（监听主机自用；客户端经复制 OnRep 触发）
	}
}

void AMGC_SDPlayerState::AddCompletedTask()
{
	if (!HasAuthority()) return;
	++CompletedTaskCount;
	OnRep_CompletedTaskCount(); // 服务端本机立即生效（客户端经复制 OnRep 触发）
}

void AMGC_SDPlayerState::SetPendingTaskStations(const TArray<int32>& InStations)
{
	if (!HasAuthority()) return;
	PendingTaskStations = InStations;
}

// ---------------- OnRep ----------------

void AMGC_SDPlayerState::OnRep_SecretRole()
{
	OnSecretRoleChanged.Broadcast(SecretRole);
}

void AMGC_SDPlayerState::OnRep_Ghost()
{
	OnGhostChanged.Broadcast(bGhost);
}

void AMGC_SDPlayerState::OnRep_CompletedTaskCount()
{
	OnCompletedTaskCountChanged.Broadcast(CompletedTaskCount);
}

void AMGC_SDPlayerState::OnRep_KillCdRemaining()
{
	OnKillCdChanged.Broadcast(KillCdRemaining);
}
