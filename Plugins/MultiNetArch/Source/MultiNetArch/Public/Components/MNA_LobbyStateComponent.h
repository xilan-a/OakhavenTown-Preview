// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_LobbyStateComponent.generated.h"

class AController;
class APlayerController;
class APlayerState;
class AMNA_WorldPingActor;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FMNA_OnCaptureReconnectSnapshotNative, AController* /*ExitingController*/, APawn* /*PreservedPawn*/, FMNA_ReconnectPlayerSnapshot& /*InOutSnapshot*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FMNA_OnRestoreReconnectSnapshotNative, APlayerController* /*ReconnectingPC*/, APawn* /*RestoredPawn*/, const FMNA_ReconnectPlayerSnapshot& /*RestoredSnapshot*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FMNA_OnHostBanRecordsChangedAuthorityNative, const TArray<FMNA_HostBanRecord>& /*BanRecords*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FMNA_OnReconnectTokenIssuedAuthorityNative, APlayerController* /*PlayerController*/, const FString& /*StablePlayerId*/, const FString& /*ReconnectToken*/);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnLobbyPhaseChangedSignature, EMNA_LobbyPhase, NewPhase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMNA_OnLobbyRosterChangedSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnLobbyCountdownChangedSignature, int32, RemainingSeconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnWorldPingsChangedSignature, const TArray<FMNA_WorldPingItem>&, ActivePings);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnVoteSessionUpdatedSignature, const FMNA_VoteSessionState&, VoteState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMNA_OnVoteSessionResolvedSignature, const FMNA_VoteSessionState&, FinalVoteState, EMNA_VoteResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnDisconnectedGraceChangedSignature, const TArray<FMNA_DisconnectedPawnRecord>&, ActiveGraceRecords);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMNA_OnDisconnectedGraceRestoredSignature, const FString&, StablePlayerId, APawn*, RestoredPawn);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMNA_OnReconnectSnapshotRestoredSignature, const FString&, StablePlayerId, const FMNA_ReconnectPlayerSnapshot&, RestoredSnapshot);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnDisconnectedGraceExpiredSignature, const FString&, StablePlayerId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnPlayerPermissionsChangedSignature, const TArray<FMNA_PlayerPermissionRecord>&, PlayerPermissions);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnHostBanListChangedSignature, const TArray<FMNA_HostBanRecord>&, BanRecords);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnRoomBaseSettingsChangedSignature, const FMNA_RoomBaseSettings&, NewSettings);

/**
 * Replicated component mounted on AGameStateBase that manages the authoritative Lobby phase,
 * host identification, ready check evaluation, 3D tactical world pings, collective voting,
 * spectator mode, host authority, and ReconnectGracePeriod.
 * Implementation is modularized across domain-specific translation units (Core, Voting, Reconnect, HostAuthority, SpectatorPing).
 */
UCLASS(ClassGroup = (MultiNetArch), meta = (BlueprintSpawnableComponent))
class MULTINETARCH_API UMNA_LobbyStateComponent : public UActorComponent
{
	GENERATED_BODY()

	friend struct FMNA_WorldPingArray;
	friend struct FMNA_DisconnectedPawnArray;
	friend struct FMNA_PlayerPermissionArray;

public:
	UMNA_LobbyStateComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby", meta = (WorldContext = "WorldContextObject"))
	static UMNA_LobbyStateComponent* Get(const UObject* WorldContextObject);

	/** Check whether the current world is the configured Lobby map (reads DefaultLobbyMapPath from UMNA_DeveloperSettings) */
	UFUNCTION(BlueprintPure, Category = "MNA|Lobby", meta = (WorldContext = "WorldContextObject"))
	static bool IsWorldInLobbyMap(const UObject* WorldContextObject);

	/** Return synchronized server world time in seconds (AGameStateBase::GetServerWorldTimeSeconds with safe fallback) */
	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	double GetServerWorldTimeSecondsSafe() const;

	// --- GameMode Lifecycle Orchestration Facades ---

	/** Unified PreLogin gate for AGameModeBase::PreLogin */
	static bool HandleGameModePreLogin(
		const UObject* WorldContextObject,
		const FString& Options,
		const FString& Address,
		const FUniqueNetIdRepl& UniqueId,
		FString& InOutErrorMessage);

	/** Unified StartPlay orchestration for AGameModeBase::StartPlay */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void HandleGameModeStartPlay_Authority();

	/** Unified PostLogin orchestration for AGameModeBase::PostLogin */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void HandleGameModePostLogin_Authority(APlayerController* NewPlayer);

	/** Unified Pre-Logout orchestration (call BEFORE Super::Logout so Pawn preservation runs before PawnLeavingGame) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void HandleGameModePreLogout_Authority(AController* Exiting);

	/** Unified Post-Logout orchestration (call AFTER Super::Logout to re-evaluate ready state and broadcast roster changes) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void HandleGameModePostLogout_Authority(AController* Exiting);

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	EMNA_LobbyPhase GetLobbyPhase() const { return LobbyPhase; }

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	const FString& GetHostStableId() const { return HostStableId; }

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	const FString& GetRoomDisplayName() const { return RoomDisplayName; }

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	int32 GetRemainingCountdownSeconds() const;

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	double GetCountdownEndServerTime() const { return CountdownEndServerTime; }

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	FGameplayTag GetLobbyModeTag() const { return LobbyModeTag; }

	/** Whether starting a match from Lobby transitions LobbyPhase to InGame in-place instead of ServerTravel (used by Showcase/single-map modes) */
	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	bool UsesInPlaceMatchTransition() const { return bUseInPlaceMatchTransition; }

	/** Server-authoritative toggle for in-place match transition */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetUseInPlaceMatchTransition_Authority(bool bInUseInPlace);

	/** Check whether all connected players in the lobby are ready (respects bHostImplicitlyReady) */
	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	bool AreAllLobbyPlayersReady() const;

	/** Check if the given PlayerState is the authoritative Lobby Host */
	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	bool IsPlayerLobbyHost(const APlayerState* PlayerState) const;

	/** Unified check whether a controller possesses host authority (local server controller or designated Lobby Host) */
	UFUNCTION(BlueprintPure, Category = "MNA|Lobby")
	bool HasControllerHostPrivilege(const AController* Controller) const;

	/** Server-authoritative setter for LobbyPhase */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetLobbyPhase_Authority(EMNA_LobbyPhase NewPhase);

	/** Server-authoritative setter for HostStableId */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetHostStableId_Authority(const FString& InHostStableId);

	/** Server-authoritative setter for RoomDisplayName */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetRoomDisplayName_Authority(const FString& InRoomName);

	/** Server-authoritative setter for LobbyModeTag */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void SetLobbyModeTag_Authority(UPARAM(meta = (Categories = "MNA.Lobby.Mode")) FGameplayTag InModeTag);

	/** Start the pre-game ready countdown on server (or immediately start if countdown duration is 0) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	bool StartReadyCountdown_Authority(int32 OverrideCountdownSeconds = -1);

	/** Cancel an active ready countdown and revert to EMNA_LobbyPhase::Lobby */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Lobby")
	void CancelReadyCountdown_Authority();

	/** Evaluate whether a countdown should be auto-started or cancelled when ready states/roster change */
	void EvaluateReadyStateChange_Authority();

	/** Triggered locally or on replication to notify UI listeners that the lobby roster changed */
	void NotifyLobbyRosterUpdated();

	// --- Server Authority Identity & Anti-Spam Persistence Helpers ---

	/** Returns true if StablePlayerId is reserved by offline/persisted authority state (Host, Grace, Ban, Permissions, or active AutoMute) */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	bool IsStableIdReservedOffline_Authority(const FString& StablePlayerId) const;

	/** Server-only lookup/create of persistent chat anti-spam & auto-mute state keyed by StablePlayerId (prevents reconnect washout) */
	FMNA_ServerChatModerationRecord* FindOrAddServerChatModerationState_Authority(const FString& StablePlayerId);

	/** Server-only check whether StablePlayerId is currently auto-muted by the persistent anti-spam tracker */
	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	bool IsPlayerAutoMuted_Authority(const FString& StablePlayerId, double ServerNow, float& OutRemainingSeconds) const;

	// --- 3D Tactical World Ping / Waypoint System ---

	UFUNCTION(BlueprintPure, Category = "MNA|Ping")
	const TArray<FMNA_WorldPingItem>& GetActiveWorldPings() const { return ActiveWorldPings.Items; }

	UFUNCTION(BlueprintPure, Category = "MNA|Ping")
	static FString GetPingTypeDisplayName(EMNA_PingType PingType);

	/** ASCII-safe label for 3D TextRender components using default distance-field fonts */
	UFUNCTION(BlueprintPure, Category = "MNA|Ping")
	static FString GetPingTypeAsciiLabel(EMNA_PingType PingType);

	/** Server-authoritative: Check and consume per-player world ping cooldown (default 0.5s) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Ping")
	bool CheckAndConsumeWorldPingCooldown_Authority(
		const FString& StablePlayerId,
		double ServerNow,
		float CooldownSeconds,
		float& OutRemainingSeconds);

	/** Server-authoritative setter for default per-player world ping cooldown seconds */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Ping")
	void SetWorldPingCooldownSeconds_Authority(float InCooldownSeconds);

	UFUNCTION(BlueprintPure, Category = "MNA|Ping")
	float GetWorldPingCooldownSeconds() const { return WorldPingCooldownSeconds; }

	/** Server-authoritative: Add or replace a player's 3D world ping marker */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Ping")
	int32 AddWorldPing_Authority(
		const FString& SenderStableId,
		const FString& SenderNickname,
		EMNA_PingType PingType,
		const FVector& WorldLocation,
		const FVector& SurfaceNormal = FVector(0.f, 0.f, 1.f),
		AActor* TargetActor = nullptr,
		float DurationSeconds = 10.f);

	/** Server-authoritative: Remove active world ping belonging to SenderStableId */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Ping")
	bool RemoveWorldPingBySender_Authority(const FString& SenderStableId);

	/** Server-authoritative: Clear all active world pings */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Ping")
	void ClearAllWorldPings_Authority();

	/** Reconcile local non-replicated AMNA_WorldPingActor visual beacons with ActiveWorldPings */
	void SyncSpawnedWorldPingActors();

	/** Destroy all locally spawned AMNA_WorldPingActor visual beacons */
	void DestroySpawnedWorldPingActors();

	const TArray<TObjectPtr<AMNA_WorldPingActor>>& GetSpawnedWorldPingActors() const { return SpawnedWorldPingActors; }

	// --- Multiplayer Collective Vote / Ready Check System ---

	UFUNCTION(BlueprintPure, Category = "MNA|Vote")
	const FMNA_VoteSessionState& GetActiveVoteSession() const { return ActiveVoteSession; }

	UFUNCTION(BlueprintPure, Category = "MNA|Vote")
	bool IsVoteInProgress() const { return ActiveVoteSession.bIsActive; }

	/** Live remaining seconds computed from replicated EndServerWorldTimeSeconds (returns 0 for unlimited mandatory votes) */
	UFUNCTION(BlueprintPure, Category = "MNA|Vote")
	int32 GetVoteRemainingSeconds() const;

	/** Server-authoritative: Start a collective vote or ready check session */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Vote")
	bool StartVoteSession_Authority(
		EMNA_VoteType VoteType,
		const FString& TopicTitle,
		const FString& TargetPayload,
		const FString& InitiatorStableId,
		const FString& InitiatorNickname,
		int32 DurationSeconds = 30,
		int32 OverrideRequiredVoters = 0);

	/** Server-authoritative: Start a mandatory pause blocking vote session (no time limit, no auto-vote, pauses world time) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Vote")
	bool StartMandatoryVoteSession_Authority(
		EMNA_VoteType VoteType,
		const FString& TopicTitle,
		const FString& TargetPayload,
		const FString& InitiatorStableId,
		const FString& InitiatorNickname,
		int32 OverrideRequiredVoters = 0);

	/** Server-authoritative: Start a mandatory blocking vote session with full behavioral options */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Vote")
	bool StartMandatoryVoteSessionWithOptions_Authority(const FMNA_MandatoryVoteOptions& Options);

	/** Server-authoritative explicit system entry point for mandatory votes (bypasses player role checks without string backdoors) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Vote")
	bool StartMandatoryVoteSession_System(const FMNA_MandatoryVoteOptions& Options);

	/** Migrate any tracked/cast vote entry from OldStableId to NewStableId (called when client identity updates post-login) */
	void MigrateVoterStableId_Authority(const FString& OldStableId, const FString& NewStableId);

	/** Re-check bans, migrate Host/Permissions/Pings/Spectators/Moderation/Vote state on StableId change, and reconcile vote roster */
	void HandlePlayerIdentityUpdated_Authority(const FString& OldStableId, const FString& NewStableId);

	/** Returns true if PlayerState represents a valid connected non-spectating eligible voter */
	static bool IsPlayerEligibleVoter(const APlayerState* PlayerState);

	UFUNCTION(BlueprintPure, Category = "MNA|Vote")
	bool IsMandatoryVoteActive() const;

	UFUNCTION(BlueprintPure, Category = "MNA|Vote")
	bool IsWorldPausedByMandatoryVote() const;

	/** Server-authoritative: Record a player's Yes/No vote and immediately evaluate quorum/resolution */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Vote")
	bool CastVote_Authority(const FString& VoterStableId, bool bApprove);

	/** Server-authoritative: Cancel the current vote session */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Vote")
	void CancelVoteSession_Authority();

	/** Server-authoritative alias: Cancel the currently active vote session and release any mandatory pause */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Vote")
	void CancelActiveVote_Authority();

	// --- Reconnect Grace Period (Disconnected Pawn Preservation & In-Place Re-Possession) ---

	UFUNCTION(BlueprintPure, Category = "MNA|Reconnect")
	const TArray<FMNA_DisconnectedPawnRecord>& GetDisconnectedPawnRecords() const { return ActiveDisconnectedRecords.Items; }

	UFUNCTION(BlueprintPure, Category = "MNA|Reconnect")
	bool HasPendingReconnectPawn(const FString& StablePlayerId) const;

	UFUNCTION(BlueprintPure, Category = "MNA|Reconnect")
	bool FindDisconnectedPawnRecord(const FString& StablePlayerId, FMNA_DisconnectedPawnRecord& OutRecord) const;

	/** Compute live remaining grace seconds for a disconnected record using synchronized server world time */
	UFUNCTION(BlueprintPure, Category = "MNA|Reconnect")
	int32 GetRecordRemainingGraceSeconds(const FMNA_DisconnectedPawnRecord& Record) const;

	/**
	 * Server-authoritative: Called during GameMode::Logout when a client disconnects.
	 * Unpossesses and preserves the player's Pawn in-place for ReconnectGracePeriodSeconds instead of letting
	 * APlayerController::PawnLeavingGame destroy it.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Reconnect")
	bool PreserveDisconnectedPlayerPawn_Authority(
		AController* ExitingController,
		const FString& ExplicitStableId = TEXT(""),
		float OverrideGraceSeconds = -1.f);

	/**
	 * Server-authoritative: Called when a player reconnects (PostLogin or ServerRegisterClientIdentity).
	 * If a preserved Pawn exists within the grace window for their StablePlayerId, destroys any temporary newly-spawned
	 * default pawn and directly re-possesses the preserved Pawn at its exact state and transform.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Reconnect")
	bool TryRestoreDisconnectedPlayerPawn_Authority(
		APlayerController* ReconnectingPC,
		const FString& ExplicitStableId = TEXT(""));

	/**
	 * Server-authoritative: Immediately expire a disconnected player's grace record (and optionally destroy the preserved Pawn).
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Reconnect")
	bool ExpireDisconnectedPlayerPawn_Authority(const FString& StablePlayerId, bool bDestroyPreservedPawn = true);

	/** Server-authoritative: Clear all disconnected pawn records */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Reconnect")
	void ClearAllDisconnectedPawns_Authority(bool bDestroyPreservedPawns = true);

	/** Advance grace timer by DeltaSeconds on server (used by 1Hz timer, paused real-time tick, and deterministic unit tests) */
	void AdvanceReconnectGraceTime_Authority(float DeltaSeconds);

	/** Serialize all UPROPERTY(SaveGame) fields on SourceObject into OutBytes via ArIsSaveGame */
	static void SerializeObjectSaveGameProperties(UObject* SourceObject, TArray<uint8>& OutBytes);

	/** Deserialize all UPROPERTY(SaveGame) fields from InBytes onto TargetObject via ArIsSaveGame */
	static bool DeserializeObjectSaveGameProperties(UObject* TargetObject, const TArray<uint8>& InBytes);

	/** Query a pending reconnect gameplay snapshot captured during PreserveDisconnectedPlayerPawn_Authority */
	UFUNCTION(BlueprintPure, Category = "MNA|Reconnect")
	bool FindReconnectPlayerSnapshot(const FString& StablePlayerId, FMNA_ReconnectPlayerSnapshot& OutSnapshot) const;

	/** Server-authoritative helper to store or update a custom key-value entry on a pending reconnect snapshot */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Reconnect")
	bool SetReconnectSnapshotCustomValue_Authority(const FString& StablePlayerId, FName Key, const FString& Value);

	/** Native C++ hooks fired during disconnect snapshot capture and reconnect restoration */
	FMNA_OnCaptureReconnectSnapshotNative OnCaptureReconnectSnapshotNative;
	FMNA_OnRestoreReconnectSnapshotNative OnRestoreReconnectSnapshotNative;

	/** Native server-only delegate fired when HostBanRecords changes (for targeted push to authorized Host/Moderator PCs) */
	FMNA_OnHostBanRecordsChangedAuthorityNative OnHostBanRecordsChanged_Authority;

	/** Native server-only delegate fired when a reconnect token is issued on login or identity migration */
	FMNA_OnReconnectTokenIssuedAuthorityNative OnReconnectTokenIssued_Authority;

	// --- Spectator Mode, Teammate View Cycling & Late-Join Spectator Holding ---

	/** Evaluate whether a newly joining player should be held in Spectator mode awaiting Host deployment */
	UFUNCTION(BlueprintPure, Category = "MNA|Spectator")
	bool ShouldHoldLateJoinerInSpectator(const FString& CandidateStableId) const;

	/** Server-authoritative: Put TargetPC into Spectator mode (destroying active Pawn and locking onto a live teammate if available) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Spectator")
	bool EnterPlayerSpectator_Authority(APlayerController* TargetPC, bool bLateJoinHold = false);

	/** Server-authoritative: Exit Spectator mode and spawn/possess a playable Pawn for TargetPC */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Spectator")
	bool ExitPlayerSpectatorAndSpawn_Authority(APlayerController* TargetPC, bool bAllowExitLateJoinHold = false);

	/** Server-authoritative: Cycle SpectatorPC's view target across alive non-spectating teammates (+1 next, -1 prev) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Spectator")
	bool CyclePlayerSpectatorTarget_Authority(APlayerController* SpectatorPC, int32 Direction = 1);

	/** Server-authoritative: Deploy all late-joining spectators waiting in the spectator box into the match */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Spectator")
	int32 DeployWaitingSpectators_Authority(AController* RequestingController = nullptr);

	/** Count connected players currently waiting in late-join spectator hold */
	UFUNCTION(BlueprintPure, Category = "MNA|Spectator")
	int32 GetWaitingSpectatorCount() const;

	// --- Host Authority, Per-Player Permissions, Blacklist & Room Base Settings ---

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	const TArray<FMNA_PlayerPermissionRecord>& GetPlayerPermissions() const { return PlayerPermissions.Items; }

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	const TArray<FMNA_HostBanRecord>& GetHostBanRecords() const { return HostBanRecords; }

	/** Client-local cache setter invoked by authorized Host/Moderator Client RPC (no-op on server authority) */
	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority")
	void SetClientHostBanRecords_Local(const TArray<FMNA_HostBanRecord>& InBanRecords);

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	const FMNA_RoomBaseSettings& GetRoomBaseSettings() const { return RoomBaseSettings; }

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	FMNA_PlayerPermissionRecord GetEffectivePlayerPermission(const FString& StablePlayerId) const;

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	bool CanPlayerSendChat(const FString& StablePlayerId, float& OutRemainingMuteSeconds) const;

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	bool CanPlayerPlaceWorldPing(const FString& StablePlayerId) const;

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	bool CanPlayerInitiateVote(const FString& StablePlayerId) const;

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	bool CanPlayerToggleReady(const FString& StablePlayerId) const;

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	bool IsPlayerNetworkServerHost(const FString& StablePlayerId) const;

	bool IsPlayerBanned(const FString& StablePlayerId, FString* OutReason = nullptr) const;

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority", meta = (DisplayName = "Is Player Banned"))
	bool K2_IsPlayerBanned(const FString& StablePlayerId, FString& OutReason) const;

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	bool HasControllerManagePrivilege(const AController* Controller, bool bRequireStrictHost = false) const;

	bool CanControllerManagePlayers(const AController* Controller) const { return HasControllerManagePrivilege(Controller, false); }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|HostAuthority")
	bool HostKickPlayer_Authority(AController* RequestingController, const FString& TargetStableId, const FString& Reason = TEXT(""));

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|HostAuthority")
	bool HostBanPlayer_Authority(AController* RequestingController, const FString& TargetStableId, const FString& TargetNickname, const FString& Reason = TEXT(""));

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|HostAuthority")
	bool HostUnbanPlayer_Authority(AController* RequestingController, const FString& TargetStableId);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|HostAuthority")
	bool HostSetPlayerPermissions_Authority(AController* RequestingController, const FMNA_PlayerPermissionRecord& UpdatedRecord);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|HostAuthority")
	bool HostMutePlayerChat_Authority(AController* RequestingController, const FString& TargetStableId, float DurationSeconds);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|HostAuthority")
	bool HostUpdateRoomBaseSettings_Authority(AController* RequestingController, const FMNA_RoomBaseSettings& NewSettings);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|HostAuthority")
	void RefreshConnectedPlayersPermissions_Authority();

	// --- Event-Driven Delegates ---

	UPROPERTY(BlueprintAssignable, Category = "MNA|Lobby")
	FMNA_OnLobbyPhaseChangedSignature OnLobbyPhaseChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Lobby")
	FMNA_OnLobbyRosterChangedSignature OnLobbyRosterChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Lobby")
	FMNA_OnLobbyCountdownChangedSignature OnLobbyCountdownChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Ping")
	FMNA_OnWorldPingsChangedSignature OnWorldPingsChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Vote")
	FMNA_OnVoteSessionUpdatedSignature OnVoteSessionUpdated;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Vote")
	FMNA_OnVoteSessionResolvedSignature OnVoteSessionResolved;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Reconnect")
	FMNA_OnDisconnectedGraceChangedSignature OnDisconnectedGraceChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Reconnect")
	FMNA_OnDisconnectedGraceRestoredSignature OnDisconnectedGraceRestored;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Reconnect")
	FMNA_OnReconnectSnapshotRestoredSignature OnReconnectSnapshotRestored;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Reconnect")
	FMNA_OnDisconnectedGraceExpiredSignature OnDisconnectedGraceExpired;

	UPROPERTY(BlueprintAssignable, Category = "MNA|HostAuthority")
	FMNA_OnPlayerPermissionsChangedSignature OnPlayerPermissionsChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|HostAuthority")
	FMNA_OnHostBanListChangedSignature OnHostBanListChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|HostAuthority")
	FMNA_OnRoomBaseSettingsChangedSignature OnRoomBaseSettingsChanged;

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(ReplicatedUsing = OnRep_LobbyPhase)
	EMNA_LobbyPhase LobbyPhase = EMNA_LobbyPhase::None;

	UPROPERTY(ReplicatedUsing = OnRep_HostStableId)
	FString HostStableId;

	UPROPERTY(ReplicatedUsing = OnRep_RoomDisplayName)
	FString RoomDisplayName;

	UPROPERTY(ReplicatedUsing = OnRep_RemainingCountdownSeconds)
	int32 RemainingCountdownSeconds = 0;

	UPROPERTY(ReplicatedUsing = OnRep_CountdownEndServerTime)
	double CountdownEndServerTime = 0.0;

	UPROPERTY(ReplicatedUsing = OnRep_LobbyModeTag, meta = (Categories = "MNA.Lobby.Mode"))
	FGameplayTag LobbyModeTag;

	UPROPERTY(Replicated)
	bool bUseInPlaceMatchTransition = false;

	UPROPERTY(Replicated)
	FMNA_WorldPingArray ActiveWorldPings;

	UPROPERTY(ReplicatedUsing = OnRep_ActiveVoteSession)
	FMNA_VoteSessionState ActiveVoteSession;

	UPROPERTY(ReplicatedUsing = OnRep_WorldPausedByMandatoryVote)
	bool bWorldPausedByMandatoryVote = false;

	UPROPERTY(Replicated)
	FMNA_DisconnectedPawnArray ActiveDisconnectedRecords;

	UPROPERTY(Replicated)
	FMNA_PlayerPermissionArray PlayerPermissions;

	/** Server-authoritative blacklist (not replicated globally to prevent privacy leaks; synced to authorized clients via RPC) */
	UPROPERTY(Transient)
	TArray<FMNA_HostBanRecord> HostBanRecords;

	UPROPERTY(ReplicatedUsing = OnRep_RoomBaseSettings)
	FMNA_RoomBaseSettings RoomBaseSettings;

	UFUNCTION()
	void OnRep_LobbyPhase();

	UFUNCTION()
	void OnRep_HostStableId();

	UFUNCTION()
	void OnRep_RoomDisplayName();

	UFUNCTION()
	void OnRep_RemainingCountdownSeconds();

	UFUNCTION()
	void OnRep_CountdownEndServerTime();

	UFUNCTION()
	void OnRep_LobbyModeTag();

	UFUNCTION()
	void OnRep_ActiveWorldPings();

	UFUNCTION()
	void OnRep_ActiveVoteSession();

	UFUNCTION()
	void OnRep_WorldPausedByMandatoryVote();

	UFUNCTION()
	void OnRep_ActiveDisconnectedRecords();

	UFUNCTION()
	void OnRep_PlayerPermissions();

	UFUNCTION()
	void OnRep_HostBanRecords();

	UFUNCTION()
	void OnRep_RoomBaseSettings();

private:
	void BindFastArrayOwners();
	void UpdateComponentTickState();
	void HandleFastArrayWorldPingsReplicated();
	void HandleFastArrayDisconnectedRecordsReplicated();
	void HandleFastArrayPlayerPermissionsReplicated();

	void BindWorldActorDestroyedDelegate();
	void UnbindWorldActorDestroyedDelegate();
	void HandleWorldActorDestroyed(AActor* DestroyedActor);
	void SyncLobbyHostFlags_Authority();
	void IssueAndBroadcastReconnectToken_Authority(APlayerController* TargetPC, const FString& StablePlayerId);
	int32 CountEligibleLobbyPlayers() const;

	bool IsStableIdLobbyHost(const FString& StablePlayerId) const;
	bool IsStableIdProtectedServerHost(const FString& StablePlayerId) const;
	bool IsStableIdManagePrivileged(const FString& StablePlayerId, bool bRequireStrictHost = false) const;
	APlayerState* FindConnectedPlayerStateByStableId(const FString& StablePlayerId) const;
	APlayerController* FindConnectedPlayerControllerByStableId(const FString& StablePlayerId) const;
	void DisconnectKickedOrBannedPlayer_Authority(const FString& TargetStableId, const FText& KickReasonText);
	void LoadPersistedHostBansIfEnabled_Authority();
	void PersistHostBansIfEnabled_Authority();
	void NotifyHostBanRecordsChanged_Authority();
	void PruneExpiredRecentlyKickedOrBanned_Authority(double ServerNow);
	void PruneOfflineDefaultPermissions_Authority();
	bool ApplyPlayerPermissionsInternal_Authority(
		AController* RequestingController,
		const FMNA_PlayerPermissionRecord& UpdatedRecord,
		bool bAllowModifyMuteTimestamp);

	void TickCountdownTimer();
	void TickWorldPingExpiration();
	void TickVoteTimer();
	void TickReconnectGraceTimer();
	bool StartMandatoryVoteSessionInternal_Authority(const FMNA_MandatoryVoteOptions& Options, bool bIsTrustedSystemCall);
	void EvaluateVoteResolution_Authority();
	void ResolveVoteSession_Authority(EMNA_VoteResult FinalResult);
	void HandleDisconnectedVoterGraceExpired_Authority(const FString& ExpiredStableId);
	int32 CountEligibleVoters() const;
	void GatherEligibleConnectedVoterIds(TArray<FString>& OutVoterIds, const APlayerState* ExcludedPlayerState = nullptr) const;
	void ApplyMandatoryVotePause_Authority(const APlayerState* ExcludedPlayerState = nullptr);
	void ClearMandatoryVotePause_Authority();
	void ReconcileActiveVoteRoster_Authority(const APlayerState* ExcludedPlayerState = nullptr, const FString& ExplicitDisconnectedStableId = TEXT(""));

	void ReassignSpectatorsWatchingStableId_Authority(const FString& TargetStableId, const AController* ExcludedController = nullptr);
	void CleanupSpectatorCacheForController_Authority(const AController* ExitingController);

	UPROPERTY(Transient)
	TArray<TObjectPtr<AMNA_WorldPingActor>> SpawnedWorldPingActors;

	TMap<FString, FMNA_ReconnectPlayerSnapshot> ActiveReconnectSnapshots;
	TMap<FString, TArray<uint8>> ActiveLobbyCompSaveGameBytes;
	TMap<TWeakObjectPtr<AController>, FTransform> LastPreSpectatorTransforms;
	TMap<TWeakObjectPtr<AController>, TWeakObjectPtr<UClass>> LastPreSpectatorPawnClasses;

	TMap<FString, FMNA_ServerChatModerationRecord> ServerChatModerationStates;
	TMap<FString, double> LastWorldPingServerTimeByPlayer;
	TMap<FString, double> PendingWorldPingCooldownGrants;
	TMap<FString, double> RecentlyKickedOrBannedTimestamps;
	TMap<TWeakObjectPtr<AController>, FString> PendingLogoutStableIds;

	FDelegateHandle WorldActorDestroyedHandle;
	TWeakObjectPtr<UWorld> BoundDestroyDelegateWorld;
	FTimerHandle CountdownTimerHandle;
	FTimerHandle WorldPingExpirationTimerHandle;
	FTimerHandle VoteTimerHandle;
	FTimerHandle ReconnectGraceTimerHandle;
	TArray<FString> TrackedMandatoryVoterIds;
	TWeakObjectPtr<APlayerState> MandatoryVotePauserPS;

	double LastPausedGraceWallTime = -1.0;
	double PausedGraceAccumulatedSeconds = 0.0;
	float WorldPingCooldownSeconds = 0.5f;
	int32 LastResolvedVoteId = 0;
	bool bMandatoryUsedExplicitOverrideCount = false;
	bool bRoomBaseSettingsCustomized = false;
	bool bLoadedPersistedHostBans = false;
	int32 NextPingId = 1;
	int32 NextVoteId = 1;
	int32 NextJoinOrderIndex = 1;
};
