// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "Types/MNA_SessionTypes.h"
#include "SaveGame/MNA_SaveGame.h"
#include "MNA_SessionSubsystem.generated.h"

class FOnlineSessionSearch;
class APlayerController;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnCreateSessionComplete, bool, bWasSuccessful);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMNA_OnFindSessionsComplete, const TArray<FMNA_SessionSearchResult>&, SessionResults, bool, bWasSuccessful);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnJoinSessionComplete, bool, bWasSuccessful);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnDestroySessionComplete, bool, bWasSuccessful);

/**
 * MultiNetArch Session & Roster Authority Subsystem.
 *
 * Supports OnlineSubsystemSteam, EOS, and OnlineSubsystemNull (LAN).
 * Manages lobby creation, metadata filtering, password verification, match roster locking,
 * and cross-session StableId reconnect authorization during PreLogin.
 */
UCLASS()
class MULTINETARCH_API UMNA_SessionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	UMNA_SessionSubsystem();

	static UMNA_SessionSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Host a direct listen-server session on MapAssetPath */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void HostSession(int32 MaxPlayers = 4, bool bIsLAN = false, const FString& MapAssetPath = TEXT(""));

	/** Host a pre-game Lobby room and transition to GameMapAssetPath when starting */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void HostLobby(int32 MaxPlayers = 4, bool bIsLAN = false,
		const FString& LobbyMapAssetPath = TEXT(""),
		const FString& GameMapAssetPath = TEXT(""));

	/** Host a pre-game Lobby room with full commercial parameters (RoomName, Password, ModeTag, Metadata) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void HostLobbyWithParams(const FMNA_SessionCreateParams& Params);

	/** Called by Host in Lobby to lock the roster and travel all players to the target Game map */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	bool StartLobbyGame(const FString& OverrideGameMapPath = TEXT(""));

	/** Search available sessions (LAN or Online) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void FindSessions(int32 MaxSearchResults = 50, bool bIsLAN = false);

	/** Search available sessions with client/metadata filtering */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void FindSessionsWithFilter(const FMNA_SessionSearchFilter& Filter, bool bIsLAN = false);

	/** Join a session from the last search results by index */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void JoinSessionByIndex(int32 ResultIndex);

	/** Join a password-protected session by index */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void JoinSessionWithPassword(int32 ResultIndex, const FString& Password);

	/** Destroy the active session and unlock roster */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void DestroySession();

	/** Query the currently active OnlineSubsystem name ("STEAM", "NULL", etc.) */
	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	FString GetActiveOnlineSubsystemName() const;

	// --- Roster Whitelist & PreLogin Verification ---

	/** Lock the match roster to the initial player IDs (StableIds and Platform UniqueIds) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Whitelist")
	void BeginMatchLockRoster(const TArray<FString>& InitialAllowedIds);

	/** Register a lobby member ID (both StableId and UniqueId) before match starts */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Whitelist")
	void RegisterLobbyMember(const FString& PlayerId);

	/** Unregister a lobby member ID when leaving before match starts */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Whitelist")
	void UnregisterLobbyMember(const FString& PlayerId);

	/** Unlock the roster and clear whitelist */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Whitelist")
	void EndMatchUnlockRoster();

	/** Temporarily ban/kick a player from the current lobby by StableId (with optional reason and disconnect control) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Whitelist")
	void BanFromCurrentSession(const FString& StablePlayerId, const FString& BanReason = TEXT(""), bool bKickConnectedPlayers = true);

	/** Remove a player from the current session ban list by StableId */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Whitelist")
	void UnbanFromCurrentSession(const FString& PlayerId);

	/** Server-authoritative: issue a high-entropy CSPRNG reconnect token bound to StablePlayerId for this session */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Identity")
	FString IssueReconnectToken_Authority(const FString& StablePlayerId);

	/** Server-authoritative: constant-time verification of a client-presented reconnect token against issued session tokens */
	UFUNCTION(BlueprintPure, Category = "MNA|Session|Identity")
	bool VerifyReconnectToken_Authority(const FString& StablePlayerId, const FString& ProvidedToken) const;

	/** Server-authoritative: revoke any previously issued reconnect token for StablePlayerId */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Identity")
	void RevokeReconnectToken_Authority(const FString& StablePlayerId);

	/** Check whether a player ID is in the locked initial/deployed match participant whitelist */
	UFUNCTION(BlueprintPure, Category = "MNA|Session|Whitelist")
	bool IsAllowedMatchPlayer(const FString& PlayerId) const;

	/** Check whether a player ID is currently banned from this session */
	UFUNCTION(BlueprintPure, Category = "MNA|Session|Whitelist")
	bool IsPlayerBannedFromSession(const FString& PlayerId) const;

	/** Get all currently banned player IDs in this session */
	UFUNCTION(BlueprintPure, Category = "MNA|Session|Whitelist")
	TArray<FString> GetBannedPlayers() const;

	/** Record or update the last known nickname for a StablePlayerId (used for save roster display) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Save")
	void RecordPlayerKnownNickname(const FString& StableId, const FString& Nickname);

	/** Lookup the last known nickname for a StablePlayerId */
	UFUNCTION(BlueprintPure, Category = "MNA|Session|Save")
	FString GetPlayerLastKnownNickname(const FString& StableId) const;

	/** Export authoritative session roster, whitelist, ban list, and metadata into FMNA_SessionSaveData */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Save")
	void ExportSessionSaveData(FMNA_SessionSaveData& OutSaveData) const;

	/** Restore session whitelist, ban list, and metadata from FMNA_SessionSaveData */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Save")
	void ImportSessionSaveData(const FMNA_SessionSaveData& InSaveData);

	/** Create a populated UMNA_SaveGame object for embedding into a master project save or saving to a slot */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Save")
	UMNA_SaveGame* CreateSessionSaveObject() const;

	/** Apply a loaded UMNA_SaveGame object back into the session subsystem */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session|Save")
	bool ApplySessionSaveObject(const UMNA_SaveGame* SaveObject);

	/**
	 * Authoritative PreLogin gate called by AGameModeBase::PreLogin.
	 * Verifies:
	 * 1. Session kick/ban list
	 * 2. Room password if in Lobby phase and password is set
	 * 3. Match roster whitelist when bIsMatchInProgress is true (checks both UniqueIdString AND ?StableId= from OptionsString)
	 */
	UFUNCTION(BlueprintPure, Category = "MNA|Session|Whitelist")
	bool IsPreLoginAllowed(const FString& UniqueIdString, const FString& OptionsString = TEXT("")) const;

	/** Detailed PreLogin check returning a human-readable rejection reason if blocked */
	bool EvaluatePreLogin(const FString& UniqueIdString, const FString& OptionsString, FString& OutErrorMessage) const;

	UFUNCTION(BlueprintPure, Category = "MNA|Session|Whitelist")
	bool IsMatchInProgress() const { return bIsMatchInProgress; }

	UFUNCTION(BlueprintPure, Category = "MNA|Session|Whitelist")
	bool IsLobbyJoinLocked() const { return bIsMatchInProgress; }

	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	bool IsManagedLobbySession() const { return bPendingHostIsLobby || bIsMatchInProgress; }

	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	int32 GetLobbyMaxPlayers() const { return PendingMaxPlayers; }

	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void SetLobbyMaxPlayers(int32 InMaxPlayers);

	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void SetActiveRoomPassword(const FString& RawPassword);

	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	const FMNA_SessionCreateParams& GetActiveSessionParams() const { return ActiveSessionParams; }

	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	void SetPendingLobbySaveSlot(const FString& InSaveSlot);

	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	const FString& GetPendingLobbySaveSlot() const { return PendingLobbySaveSlot; }

	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	const TArray<FMNA_SessionSearchResult>& GetLastSearchResults() const { return CachedSearchResults; }

	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	bool IsHostPendingLobby() const { return bPendingHostIsLobby; }

	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	FString GetPendingGameMapPath() const { return PendingGameMapPath; }

	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	FString GetActiveRoomName() const { return ActiveSessionParams.RoomName; }

	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	bool HasActivePassword() const { return !ActivePasswordDigest.IsEmpty(); }

	/** Utility cryptographic password hash helper (retained for backwards compatibility; never advertised in session metadata) */
	UFUNCTION(BlueprintPure, Category = "MNA|Session")
	static FString ComputePasswordHash(const FString& RawPassword);

	/** Host authority: Kick a player from the lobby by their StablePlayerId */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	bool KickPlayerFromLobby(APlayerController* RequestingHostPC, const FString& TargetStableId, const FText& KickReason);

	/** Host authority: Transfer lobby/room host privileges to another connected player by StablePlayerId */
	UFUNCTION(BlueprintCallable, Category = "MNA|Session")
	bool TransferLobbyHost(APlayerController* RequestingHostPC, const FString& NewHostStableId);

	// --- Delegates ---

	UPROPERTY(BlueprintAssignable, Category = "MNA|Session")
	FMNA_OnCreateSessionComplete OnCreateSessionCompleteEvent;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Session")
	FMNA_OnFindSessionsComplete OnFindSessionsCompleteEvent;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Session")
	FMNA_OnJoinSessionComplete OnJoinSessionCompleteEvent;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Session")
	FMNA_OnDestroySessionComplete OnDestroySessionCompleteEvent;

private:
	struct FMNA_IssuedTokenDigest
	{
		FString Salt;
		FString Digest;
	};

	IOnlineSessionPtr GetSessionInterface() const;
	void CreateSessionInternal(const FMNA_SessionCreateParams& Params, bool bIsLobby);
	void JoinSessionInternal(int32 ResultIndex);
	void SyncActiveSessionSettingsToOSS();
	void UpdateActivePasswordDigest(const FString& RawPassword);

	void HandleCreateSessionComplete(FName SessionName, bool bWasSuccessful);
	void HandleFindSessionsComplete(bool bWasSuccessful);
	void HandleJoinSessionComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result);
	void HandleDestroySessionComplete(FName SessionName, bool bWasSuccessful);

	FDelegateHandle CreateSessionCompleteHandle;
	FDelegateHandle FindSessionsCompleteHandle;
	FDelegateHandle JoinSessionsCompleteHandle;
	FDelegateHandle DestroySessionCompleteHandle;

	TSharedPtr<FOnlineSessionSearch> LastSessionSearch;
	TArray<FMNA_SessionSearchResult> CachedSearchResults;
	FMNA_SessionSearchFilter ActiveSearchFilter;
	bool bHasActiveSearchFilter = false;

	FMNA_SessionCreateParams ActiveSessionParams;
	FString ActivePasswordSalt;
	FString ActivePasswordDigest;
	FString PendingJoinPassword;
	FString PendingLobbySaveSlot;

	FString PendingTravelMapPath;
	FString PendingGameMapPath;
	int32 PendingMaxPlayers = 4;
	bool bPendingIsLAN = false;
	bool bPendingHostIsLobby = false;
	bool bRecreateSessionAfterDestroy = false;
	bool bJoinSessionAfterDestroy = false;
	int32 PendingJoinResultIndex = INDEX_NONE;

	bool bIsMatchInProgress = false;
	TSet<FString> AllowedMatchPlayers;
	TSet<FString> LobbyRegisteredMembers;
	TSet<FString> BannedSessionPlayers;
	TMap<FString, FString> PlayerLastKnownNicknames;
	TMap<FString, FMNA_IssuedTokenDigest> IssuedReconnectTokens;
};
