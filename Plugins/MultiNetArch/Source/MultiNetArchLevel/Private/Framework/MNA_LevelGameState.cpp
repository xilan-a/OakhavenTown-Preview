// Copyright Cooker Team. All Rights Reserved.

#include "Framework/MNA_LevelGameState.h"
#include "Framework/MNA_LevelPlayerController.h"
#include "UI/MNA_LevelControlCenterWidget.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Subsystems/MNA_NetDiagnosticsWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

AMNA_LevelGameState::AMNA_LevelGameState()
{
	MNALobbyStateComponent = CreateDefaultSubobject<UMNA_LobbyStateComponent>(TEXT("MNALobbyStateComponent"));
	MNAChatStateComponent = CreateDefaultSubobject<UMNA_ChatStateComponent>(TEXT("MNAChatStateComponent"));
}

bool AMNA_LevelGameState::HasOtherActiveAuthorityShowcaseWorld(const AMNA_LevelGameState* ExcludingGameState)
{
	if (!GEngine) return false;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* CandidateWorld = Context.World();
		if (!IsValid(CandidateWorld) || CandidateWorld->bIsTearingDown) continue;
		const AMNA_LevelGameState* CandidateGS = CandidateWorld->GetGameState<AMNA_LevelGameState>();
		if (IsValid(CandidateGS) && CandidateGS != ExcludingGameState && CandidateGS->HasAuthority() && !CandidateGS->IsDisconnectedStandalonePreview())
		{
			return true;
		}
	}
	return false;
}

void AMNA_LevelGameState::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Only clean up global process-level runtime overrides when tearing down the last active authoritative showcase world.
	// Clients and disconnected standalone preview worlds never clear the Listen Server's shared Multi-PIE config override.
	if (HasAuthority() && !bIsDisconnectedStandalonePreview)
	{
		if (UMNA_NetDiagnosticsWorldSubsystem* DiagSub = UMNA_NetDiagnosticsWorldSubsystem::Get(this))
		{
			DiagSub->ResetNetSimulation();
		}
		if (!HasOtherActiveAuthorityShowcaseWorld(this))
		{
			UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AMNA_LevelGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMNA_LevelGameState, ReplicatedConfigState);
	DOREPLIFETIME(AMNA_LevelGameState, ReplicatedNetSimPreset);
	DOREPLIFETIME(AMNA_LevelGameState, ReplicatedServerListenPort);
}

void AMNA_LevelGameState::SetShowcaseFeatureConfigOverride_Authority(const FMNA_FeatureConfig& NewConfig)
{
	if (!HasAuthority()) return;
	ReplicatedConfigState.bHasOverride = true;
	ReplicatedConfigState.FeatureConfig = NewConfig;
	UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(NewConfig);
	ForceNetUpdate();
	RefreshLocalControlCenterWidgets();
}

void AMNA_LevelGameState::ClearShowcaseFeatureConfigOverride_Authority()
{
	if (!HasAuthority()) return;
	ReplicatedConfigState.bHasOverride = false;
	ReplicatedNetSimPreset = EMNA_NetSimPreset::Off;
	if (UMNA_NetDiagnosticsWorldSubsystem* DiagSub = UMNA_NetDiagnosticsWorldSubsystem::Get(this))
	{
		DiagSub->ResetNetSimulation();
	}
	UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
	ReplicatedConfigState.FeatureConfig = UMNA_DeveloperSettings::GetActiveConfig();
	ForceNetUpdate();
	RefreshLocalControlCenterWidgets();
}

void AMNA_LevelGameState::SetShowcaseNetSimPreset_Authority(EMNA_NetSimPreset NewPreset)
{
	if (!HasAuthority()) return;
	ReplicatedNetSimPreset = NewPreset;
	// Single-end injection on Server authority only (clients experience the server's real UNetDriver lag/loss without double-stacking RTT/loss)
	UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(this, NewPreset);
	ForceNetUpdate();
	RefreshLocalControlCenterWidgets();
}

void AMNA_LevelGameState::SetReplicatedServerListenPort_Authority(int32 InPort)
{
	if (!HasAuthority() || InPort <= 0 || InPort > 65535) return;
	if (ReplicatedServerListenPort == InPort) return;
	ReplicatedServerListenPort = InPort;
	ForceNetUpdate();
}

void AMNA_LevelGameState::OnRep_ReplicatedConfigState()
{
	if (ReplicatedConfigState.bHasOverride)
	{
		UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(ReplicatedConfigState.FeatureConfig);
	}
	else
	{
		UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
	}
	RefreshLocalControlCenterWidgets();
}

void AMNA_LevelGameState::OnRep_ReplicatedNetSimPreset()
{
	// Do NOT call ApplyNetSimulationPreset on clients to avoid compounding server + client PktLag/PktLoss (double RTT & compounded loss).
	RefreshLocalControlCenterWidgets();
}

void AMNA_LevelGameState::RefreshLocalControlCenterWidgets()
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (MNALobbyStateComponent) MNALobbyStateComponent->SyncSpawnedWorldPingActors();

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC || !PC->IsLocalController()) continue;

		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(PC))
		{
			ChatCtrl->RefreshNetHealthOverlay(true);
		}

		if (AMNA_LevelPlayerController* LevelPC = Cast<AMNA_LevelPlayerController>(PC))
		{
			if (UMNA_LevelControlCenterWidget* CtrlWidget = LevelPC->GetControlCenterWidget())
			{
				if (LevelPC->IsControlCenterUIOpen())
				{
					CtrlWidget->RefreshFromActiveSettings();
				}
			}
		}
	}
}
