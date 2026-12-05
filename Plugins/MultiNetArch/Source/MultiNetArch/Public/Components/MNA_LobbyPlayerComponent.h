// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_LobbyPlayerComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMNA_OnLobbyPlayerReadyChanged, UMNA_LobbyPlayerComponent*, PlayerComp, bool, bIsReady);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMNA_OnPlayerOnlineStatusChanged, UMNA_LobbyPlayerComponent*, PlayerComp, EMNA_PlayerOnlineStatus, NewStatus);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMNA_OnPlayerSpectatorStateChanged, UMNA_LobbyPlayerComponent*, PlayerComp, bool, bIsSpectating);

/**
 * Replicated component mounted on APlayerState that tracks per-player Lobby Ready state,
 * authoritative Host flag (fixing PlayerArray[0] replication order assumptions), and join order.
 */
UCLASS(ClassGroup = (MultiNetArch), meta = (BlueprintSpawnableComponent))
class MULTINETARCH_API UMNA_LobbyPlayerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMNA_LobbyPlayerComponent();

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	static UMNA_LobbyPlayerComponent* FindLobbyPlayerComponent(const AActor* Actor);

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	bool IsLobbyReady() const { return bLobbyReady; }

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	bool IsLobbyHost() const { return bIsHost; }

	/** True only for the Listen Server local player (network [Server] role), independent of logical Lobby Host transfer */
	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	bool IsNetworkServerHost() const { return bIsNetworkServerHost; }

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	int32 GetJoinOrderIndex() const { return JoinOrderIndex; }

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	EMNA_PlayerOnlineStatus GetOnlineStatus() const { return OnlineStatus; }

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	bool IsPlayerAFK() const { return OnlineStatus == EMNA_PlayerOnlineStatus::AFK; }

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	EMNA_PlayerPrivilegeRole GetPrivilegeRole() const { return bIsHost ? EMNA_PlayerPrivilegeRole::Host : PrivilegeRole; }

	UFUNCTION(BlueprintPure, Category = "MNA|Spectator")
	bool IsSpectating() const { return SpectatorState.bIsSpectating; }

	UFUNCTION(BlueprintPure, Category = "MNA|Spectator")
	bool IsWaitingForLateJoinDeploy() const { return SpectatorState.bWaitingForLateJoinDeploy; }

	UFUNCTION(BlueprintPure, Category = "MNA|Spectator")
	const FString& GetSpectatedTargetStableId() const { return SpectatorState.SpectatedTargetStableId; }

	UFUNCTION(BlueprintPure, Category = "MNA|Spectator")
	const FString& GetSpectatedTargetNickname() const { return SpectatorState.SpectatedTargetNickname; }

	/** Server-authoritative setter for spectator & late-join holding state */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Spectator")
	void SetSpectatorState_Authority(
		bool bInSpectating,
		bool bInWaitingForDeploy,
		const FString& InTargetStableId = TEXT(""),
		const FString& InTargetNickname = TEXT(""));

	/** Gameplay key-value attributes marked SaveGame for automatic ArIsSaveGame preservation across ReconnectGracePeriod */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect")
	TMap<FName, FString> SavedGameplayAttributes;

	/** Server-authoritative setter for player ready state */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetLobbyReady_Authority(bool bInReady);

	/** Server-authoritative setter for player online/AFK status */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetOnlineStatus_Authority(EMNA_PlayerOnlineStatus InStatus);

	/** Server-authoritative setter for host badge */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetIsHost_Authority(bool bInIsHost);

	/** Server-authoritative setter for player room privilege role */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|HostAuthority")
	void SetPrivilegeRole_Authority(EMNA_PlayerPrivilegeRole InRole);

	/** Server-authoritative setter for network server topology role */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetIsNetworkServerHost_Authority(bool bInIsNetworkServerHost);

	/** Server-authoritative setter for deterministic join order */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetJoinOrderIndex_Authority(int32 InOrderIndex);

	/** Copy replicated lobby player state across SeamlessTravel PlayerState transition */
	void CopyPropertiesFrom_Authority(const UMNA_LobbyPlayerComponent* SourceComp);

	UPROPERTY(BlueprintAssignable, Category = "MNA|Lobby")
	FMNA_OnLobbyPlayerReadyChanged OnLobbyReadyChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Lobby")
	FMNA_OnPlayerOnlineStatusChanged OnOnlineStatusChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Spectator")
	FMNA_OnPlayerSpectatorStateChanged OnSpectatorStateChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(ReplicatedUsing = OnRep_LobbyReady)
	bool bLobbyReady = false;

	UPROPERTY(ReplicatedUsing = OnRep_IsHost)
	bool bIsHost = false;

	UPROPERTY(ReplicatedUsing = OnRep_IsNetworkServerHost)
	bool bIsNetworkServerHost = false;

	UPROPERTY(ReplicatedUsing = OnRep_JoinOrderIndex)
	int32 JoinOrderIndex = 0;

	UPROPERTY(ReplicatedUsing = OnRep_OnlineStatus)
	EMNA_PlayerOnlineStatus OnlineStatus = EMNA_PlayerOnlineStatus::Online;

	UPROPERTY(ReplicatedUsing = OnRep_PrivilegeRole)
	EMNA_PlayerPrivilegeRole PrivilegeRole = EMNA_PlayerPrivilegeRole::Member;

	UPROPERTY(ReplicatedUsing = OnRep_SpectatorState)
	FMNA_SpectatorPlayerState SpectatorState;

	UFUNCTION()
	void OnRep_LobbyReady();

	UFUNCTION()
	void OnRep_IsHost();

	UFUNCTION()
	void OnRep_IsNetworkServerHost();

	UFUNCTION()
	void OnRep_JoinOrderIndex();

	UFUNCTION()
	void OnRep_OnlineStatus();

	UFUNCTION()
	void OnRep_PrivilegeRole();

	UFUNCTION()
	void OnRep_SpectatorState();

private:
	void NotifyLobbyStateRosterUpdated();
};
