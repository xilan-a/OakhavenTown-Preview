// Copyright Cooker Team. All Rights Reserved.

#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

UMNA_LobbyPlayerComponent::UMNA_LobbyPlayerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UMNA_LobbyPlayerComponent* UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(const AActor* Actor)
{
	if (!IsValid(Actor)) return nullptr;
	if (UMNA_LobbyPlayerComponent* Direct = Actor->FindComponentByClass<UMNA_LobbyPlayerComponent>()) return Direct;
	if (const AController* Ctrl = Cast<AController>(Actor))
	{
		if (Ctrl->PlayerState) return Ctrl->PlayerState->FindComponentByClass<UMNA_LobbyPlayerComponent>();
	}
	if (const APawn* Pawn = Cast<APawn>(Actor))
	{
		if (Pawn->GetPlayerState()) return Pawn->GetPlayerState()->FindComponentByClass<UMNA_LobbyPlayerComponent>();
	}
	return nullptr;
}

void UMNA_LobbyPlayerComponent::BeginPlay()
{
	Super::BeginPlay();

	if (APlayerState* PS = Cast<APlayerState>(GetOwner()))
	{
		if (PS->HasAuthority())
		{
			UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
			if (AController* OwningController = PS->GetOwningController())
			{
				const APlayerController* OwningPC = Cast<APlayerController>(OwningController);
				const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
				const bool bIsStandaloneFirstOrLocalPlayer = (OwningController->GetNetMode() != NM_Standalone) ||
					(OwningPC && OwningPC->GetLocalPlayer() != nullptr) ||
					(!GS || GS->PlayerArray.Num() <= 1 || GS->PlayerArray[0] == PS);
				const bool bIsLocalServerHost = OwningController->IsLocalController() && bIsStandaloneFirstOrLocalPlayer;

				SetIsNetworkServerHost_Authority(bIsLocalServerHost);
				if (bIsLocalServerHost && !bIsHost && (!LobbyState || LobbyState->GetHostStableId().IsEmpty()))
				{
					SetIsHost_Authority(true);
					if (LobbyState && LobbyState->GetHostStableId().IsEmpty())
					{
						const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
						if (!StableId.IsEmpty()) LobbyState->SetHostStableId_Authority(StableId);
					}
				}
			}
		}
	}

	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	const UWorld* World = GetWorld();
	const bool bIsTeardown = !World || World->bIsTearingDown ||
		EndPlayReason == EEndPlayReason::LevelTransition ||
		EndPlayReason == EEndPlayReason::EndPlayInEditor ||
		EndPlayReason == EEndPlayReason::Quit;
	if (!bIsTeardown)
	{
		NotifyLobbyStateRosterUpdated();
	}
	Super::EndPlay(EndPlayReason);
}

void UMNA_LobbyPlayerComponent::SetLobbyReady_Authority(bool bInReady)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (LobbyState)
	{
		if (const APlayerState* PS = Cast<APlayerState>(OwnerActor))
		{
			const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd();
			if (!StableId.IsEmpty() && !LobbyState->CanPlayerToggleReady(StableId)) return;
		}
	}

	if (bLobbyReady == bInReady) return;

	bLobbyReady = bInReady;

	bool bStatusChanged = false;
	if (!SpectatorState.bIsSpectating &&
		OnlineStatus != EMNA_PlayerOnlineStatus::AFK &&
		OnlineStatus != EMNA_PlayerOnlineStatus::Busy)
	{
		const EMNA_PlayerOnlineStatus DesiredStatus = bLobbyReady
			? EMNA_PlayerOnlineStatus::Ready
			: EMNA_PlayerOnlineStatus::Online;
		if (OnlineStatus != DesiredStatus)
		{
			OnlineStatus = DesiredStatus;
			bStatusChanged = true;
		}
	}

	OwnerActor->ForceNetUpdate();
	if (bStatusChanged) OnOnlineStatusChanged.Broadcast(this, OnlineStatus);
	OnRep_LobbyReady();

	if (LobbyState)
	{
		LobbyState->EvaluateReadyStateChange_Authority();
	}
}

void UMNA_LobbyPlayerComponent::SetIsHost_Authority(bool bInIsHost)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const bool bHostChanged = (bIsHost != bInIsHost);
	const EMNA_PlayerPrivilegeRole DesiredRole = bInIsHost
		? EMNA_PlayerPrivilegeRole::Host
		: (PrivilegeRole == EMNA_PlayerPrivilegeRole::Host ? EMNA_PlayerPrivilegeRole::Member : PrivilegeRole);
	const bool bRoleChanged = (PrivilegeRole != DesiredRole);
	if (!bHostChanged && !bRoleChanged) return;

	bIsHost = bInIsHost;
	PrivilegeRole = DesiredRole;

	OwnerActor->ForceNetUpdate();
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::SetPrivilegeRole_Authority(EMNA_PlayerPrivilegeRole InRole)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	const EMNA_PlayerPrivilegeRole EffectiveRole = bIsHost ? EMNA_PlayerPrivilegeRole::Host : InRole;
	if (PrivilegeRole == EffectiveRole) return;

	PrivilegeRole = EffectiveRole;
	OwnerActor->ForceNetUpdate();
	OnRep_PrivilegeRole();
}

void UMNA_LobbyPlayerComponent::SetIsNetworkServerHost_Authority(bool bInIsNetworkServerHost)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (bIsNetworkServerHost == bInIsNetworkServerHost) return;

	bIsNetworkServerHost = bInIsNetworkServerHost;
	OwnerActor->ForceNetUpdate();
	OnRep_IsNetworkServerHost();
}

void UMNA_LobbyPlayerComponent::SetJoinOrderIndex_Authority(int32 InOrderIndex)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (JoinOrderIndex == InOrderIndex) return;

	JoinOrderIndex = InOrderIndex;
	OwnerActor->ForceNetUpdate();
	OnRep_JoinOrderIndex();
}

void UMNA_LobbyPlayerComponent::SetOnlineStatus_Authority(EMNA_PlayerOnlineStatus InStatus)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (OnlineStatus == InStatus) return;

	OnlineStatus = InStatus;
	OwnerActor->ForceNetUpdate();
	OnRep_OnlineStatus();
}

void UMNA_LobbyPlayerComponent::SetSpectatorState_Authority(
	bool bInSpectating,
	bool bInWaitingForDeploy,
	const FString& InTargetStableId,
	const FString& InTargetNickname)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	FMNA_SpectatorPlayerState NextState;
	NextState.bIsSpectating = bInSpectating;
	NextState.bWaitingForLateJoinDeploy = bInSpectating && bInWaitingForDeploy;
	NextState.SpectatedTargetStableId = bInSpectating ? InTargetStableId : FString();
	NextState.SpectatedTargetNickname = bInSpectating ? InTargetNickname : FString();

	const bool bStateChanged = (SpectatorState != NextState);
	SpectatorState = MoveTemp(NextState);

	const EMNA_PlayerOnlineStatus DesiredStatus = SpectatorState.bIsSpectating
		? EMNA_PlayerOnlineStatus::Spectating
		: (OnlineStatus == EMNA_PlayerOnlineStatus::Spectating
			? (bLobbyReady ? EMNA_PlayerOnlineStatus::Ready : EMNA_PlayerOnlineStatus::Online)
			: OnlineStatus);
	const bool bStatusChanged = (OnlineStatus != DesiredStatus);
	OnlineStatus = DesiredStatus;

	if (!bStateChanged && !bStatusChanged) return;

	OwnerActor->ForceNetUpdate();
	if (bStatusChanged) OnOnlineStatusChanged.Broadcast(this, OnlineStatus);
	if (bStateChanged) OnSpectatorStateChanged.Broadcast(this, SpectatorState.bIsSpectating);
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::CopyPropertiesFrom_Authority(const UMNA_LobbyPlayerComponent* SourceComp)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !SourceComp) return;

	bLobbyReady = SourceComp->bLobbyReady;
	bIsHost = SourceComp->bIsHost;
	bIsNetworkServerHost = SourceComp->bIsNetworkServerHost;
	JoinOrderIndex = SourceComp->JoinOrderIndex;
	OnlineStatus = SourceComp->OnlineStatus;
	PrivilegeRole = SourceComp->PrivilegeRole;
	SpectatorState = SourceComp->SpectatorState;
	SavedGameplayAttributes = SourceComp->SavedGameplayAttributes;

	OwnerActor->ForceNetUpdate();
	OnLobbyReadyChanged.Broadcast(this, bLobbyReady);
	OnOnlineStatusChanged.Broadcast(this, OnlineStatus);
	OnSpectatorStateChanged.Broadcast(this, SpectatorState.bIsSpectating);
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMNA_LobbyPlayerComponent, bLobbyReady);
	DOREPLIFETIME(UMNA_LobbyPlayerComponent, bIsHost);
	DOREPLIFETIME(UMNA_LobbyPlayerComponent, bIsNetworkServerHost);
	DOREPLIFETIME(UMNA_LobbyPlayerComponent, JoinOrderIndex);
	DOREPLIFETIME(UMNA_LobbyPlayerComponent, OnlineStatus);
	DOREPLIFETIME(UMNA_LobbyPlayerComponent, PrivilegeRole);
	DOREPLIFETIME(UMNA_LobbyPlayerComponent, SpectatorState);
}

void UMNA_LobbyPlayerComponent::OnRep_LobbyReady()
{
	OnLobbyReadyChanged.Broadcast(this, bLobbyReady);
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::OnRep_IsHost()
{
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::OnRep_IsNetworkServerHost()
{
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::OnRep_JoinOrderIndex()
{
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::OnRep_OnlineStatus()
{
	OnOnlineStatusChanged.Broadcast(this, OnlineStatus);
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::OnRep_PrivilegeRole()
{
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::OnRep_SpectatorState()
{
	OnSpectatorStateChanged.Broadcast(this, SpectatorState.bIsSpectating);
	NotifyLobbyStateRosterUpdated();
}

void UMNA_LobbyPlayerComponent::NotifyLobbyStateRosterUpdated()
{
	if (UWorld* World = GetWorld())
	{
		if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World))
		{
			LobbyState->NotifyLobbyRosterUpdated();
		}
	}
}
