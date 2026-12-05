// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#include "Types/MNA_ChatTypes.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_ChatControllerComponent.generated.h"

class APlayerState;
class UUserWidget;
class UMNA_ChatWidget;
class UMNA_LobbyHUDWidget;
class UMNA_ScoreboardWidget;
class UMNA_MandatoryVoteWidget;
class UMNA_HostAdminWidget;
class UMNA_WorldPingOverlayWidget;
class UMNA_PingRadialWheelWidget;
class UMNA_SpectatorHUDWidget;
class UMNA_NetHealthWidget;
class UMNA_LobbyStateComponent;
class UMNA_LobbyPlayerComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnClientIdentityRegisteredOnServer, APlayerController*, Controller);
DECLARE_MULTICAST_DELEGATE_OneParam(FMNA_OnMandatoryVoteModalStateChangedNative, bool /*bIsActive*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FMNA_OnHostAdminPanelStateChangedNative, bool /*bIsOpen*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FMNA_OnHostAdminActionFeedback, bool /*bSuccess*/, const FString& /*ActionTag*/, const FString& /*FeedbackMessage*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FMNA_OnHostBanRecordsSynced, const TArray<FMNA_HostBanRecord>& /*BanRecords*/);

/**
 * Replicated component mounted on APlayerController that routes:
 * - Client-to-Server persistent identity registration handshake (with one-time lock, token/ban checks, and reconnect token delivery)
 * - Client-to-Server lobby ready toggle, spectator controls, host authority actions, and targeted blacklist privacy sync
 * - Client-to-Server chat sending with front-loaded token-bucket rate limiting, persistent anti-spam state, and slash-command execution
 * - Unified local UI InputMode stack arbiter (PushUIInputLayer / PopUIInputLayer / HasActiveUIInputLayer)
 */
UCLASS(ClassGroup = (MultiNetArch), meta = (BlueprintSpawnableComponent))
class MULTINETARCH_API UMNA_ChatControllerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMNA_ChatControllerComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintPure, Category = "MNA|Chat")
	static UMNA_ChatControllerComponent* FindChatControllerComponent(const AActor* Actor);

	/** Trigger local client identity handshake (automatically called on local BeginPlay or when PlayerState replicates) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity")
	void SubmitLocalClientIdentity();

	/** Server RPC: Register client's persistent GUID and custom nickname */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerRegisterClientIdentity(const FString& ClientPermanentGuid, const FString& ClientNickname);

	/** Server RPC: Register client's persistent GUID, nickname, and server-issued reconnect token */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerRegisterClientIdentityWithToken(const FString& ClientPermanentGuid, const FString& ClientNickname, const FString& ReconnectToken);

	/** Client RPC: Receive server-issued high-entropy reconnect token bound to this client's StableId */
	UFUNCTION(Client, Reliable)
	void ClientReceiveReconnectToken(const FString& StableId, const FString& ReconnectToken);

	/** Server RPC: Toggle player ready state in the Lobby */
	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Lobby")
	void ServerSetLobbyReady(bool bReady);

	/** Server RPC: Host starts or cancels the Lobby ready countdown / match transition */
	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Lobby")
	void ServerRequestToggleLobbyStart(const FString& OverrideGameMapPath = TEXT(""));

	/** Server RPC: Host requests kicking a player from the lobby by StablePlayerId */
	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Lobby")
	void ServerKickLobbyPlayer(const FString& TargetStableId);

	/** Server RPC: Set the player's online/AFK status */
	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Lobby")
	void ServerSetOnlineStatus(EMNA_PlayerOnlineStatus NewStatus);

	/** Server RPC: Host transfers room host privilege to another player by StablePlayerId */
	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Lobby")
	void ServerTransferHost(const FString& NewHostStableId);

	/** Client helper: Raycast from player camera/view and place a 3D tactical world ping */
	UFUNCTION(BlueprintCallable, Category = "MNA|Ping")
	bool RequestWorldPingFromView(EMNA_PingType PingType = EMNA_PingType::Location, float MaxTraceDistance = 10000.f);

	/** Server RPC: Place a 3D tactical world ping marker */
	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Ping")
	void ServerRequestWorldPing(
		EMNA_PingType PingType,
		FVector_NetQuantize WorldLocation,
		FVector_NetQuantizeNormal SurfaceNormal,
		AActor* TargetActor = nullptr);

	/** Server RPC: Start a collective vote or ready check session */
	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Vote")
	void ServerStartVote(EMNA_VoteType VoteType, const FString& TopicTitle, const FString& TargetPayload = TEXT(""));

	/** Server RPC: Start a mandatory pause blocking vote session */
	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Vote")
	void ServerStartMandatoryVote(EMNA_VoteType VoteType, const FString& TopicTitle, const FString& TargetPayload = TEXT(""));

	/** Server RPC: Cast a Yes/No vote on the currently active vote session */
	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Vote")
	void ServerCastVote(bool bApprove);

	/** Client-callable entry point for sending chat or executing local/server slash commands */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat")
	void SendChatOrCommand(
		const FString& RawMessage,
		UPARAM(meta = (Categories = "MNA.Chat.Channel")) FGameplayTag ChannelTag = FGameplayTag());

	/** Server RPC: Process player chat message or server-side slash command */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerSendChatMessage(const FString& RawMessage, UPARAM(meta = (Categories = "MNA.Chat.Channel")) FGameplayTag ChannelTag);

	/** Client RPC: Receive private whisper or command feedback message */
	UFUNCTION(Client, Reliable)
	void ClientReceivePrivateChatMessage(const FMNA_ChatMessageItem& PrivateMessage);

	/** Client RPC: Receive kick notification before session disconnect */
	UFUNCTION(Client, Reliable)
	void ClientNotifyKickedFromLobby(const FText& KickReason);

	/** Token-bucket check on server (exposed for unit testing) */
	bool TryConsumeRateLimitToken(double CurrentTimeSeconds);

	/** Process a slash command on server (returns true if handled as a command) */
	bool TryExecuteServerSlashCommand(const FString& TrimmedCommandLine);

	// --- Unified UI Input Mode Stack Arbiter ---

	/** Push or update a named UI input layer and apply aggregated cursor/input/movement-lock state */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI|Input")
	void PushUIInputLayer(
		FName LayerName,
		bool bUIOnly = false,
		bool bShowCursor = true,
		bool bIgnoreLook = false,
		bool bIgnoreMove = false);

	/** Pop a named UI input layer and restore the next active layer or GameOnly mode */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI|Input")
	void PopUIInputLayer(FName LayerName);

	/** Query whether a named UI input layer is currently active on the stack */
	UFUNCTION(BlueprintPure, Category = "MNA|UI|Input")
	bool HasActiveUIInputLayer(FName LayerName) const;

	// --- Local UI & Lobby Cursor Management ---

	/** Optional default class for Chat Widget */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|UI")
	TSubclassOf<UMNA_ChatWidget> ChatWidgetClass;

	/** Optional default class for Lobby HUD Widget */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|UI")
	TSubclassOf<UMNA_LobbyHUDWidget> LobbyHUDWidgetClass;

	/** Optional default class for Scoreboard Widget */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|UI")
	TSubclassOf<UMNA_ScoreboardWidget> ScoreboardWidgetClass;

	/** Optional default class for Mandatory Pause Blocking Vote Modal Widget */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|UI")
	TSubclassOf<UMNA_MandatoryVoteWidget> MandatoryVoteWidgetClass;

	/** When true, MNA delegates mandatory vote input/cursor/focus management to an external UI controller */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	bool bManageMandatoryVoteInputExternally = false;

	/** Optional default class for Host Authority & Room Management Panel Widget */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|UI")
	TSubclassOf<UMNA_HostAdminWidget> HostAdminWidgetClass;

	/** When true, MNA delegates Host Admin panel input/cursor/focus management to an external UI controller */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	bool bManageHostAdminInputExternally = false;

	// --- World Ping Radial Wheel, Spectator Controls & Network Simulation ---

	UFUNCTION(BlueprintCallable, Category = "MNA|Ping|UI")
	void OpenPingRadialWheel();

	UFUNCTION(BlueprintCallable, Category = "MNA|Ping|UI")
	bool CloseAndCommitPingRadialWheel();

	UFUNCTION(BlueprintCallable, Category = "MNA|Ping|UI")
	void CancelPingRadialWheel();

	UFUNCTION(BlueprintPure, Category = "MNA|Ping|UI")
	bool IsPingRadialWheelOpen() const;

	UFUNCTION(BlueprintCallable, Category = "MNA|Spectator")
	void RequestSetSpectating(bool bEnterSpectator);

	UFUNCTION(BlueprintCallable, Category = "MNA|Spectator")
	void ToggleSpectating();

	UFUNCTION(BlueprintCallable, Category = "MNA|Spectator")
	void RequestCycleSpectatorTarget(int32 Direction = 1);

	UFUNCTION(BlueprintCallable, Category = "MNA|Spectator")
	void RequestHostDeployWaitingSpectators();

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Spectator")
	void ServerRequestSetSpectating(bool bEnterSpectator);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Spectator")
	void ServerCycleSpectatorTarget(int32 Direction);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|Spectator")
	void ServerHostDeployWaitingSpectators();

	UFUNCTION(Client, Reliable)
	void ClientSyncSpectatorViewTarget(AActor* NewViewTarget, float BlendTime);

	UFUNCTION(BlueprintCallable, Category = "MNA|Diagnostics")
	void RequestApplyNetSimulationPreset(EMNA_NetSimPreset Preset);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerRequestApplyNetSimPreset(EMNA_NetSimPreset Preset);

	UFUNCTION(BlueprintPure, Category = "MNA|Diagnostics|UI")
	UMNA_NetHealthWidget* GetNetHealthWidget() const { return NetHealthWidgetInstance; }

	UFUNCTION(BlueprintCallable, Category = "MNA|Diagnostics|UI")
	void RegisterNetHealthWidget(UMNA_NetHealthWidget* InNetHealthWidget);

	UFUNCTION(BlueprintCallable, Category = "MNA|Diagnostics|UI")
	void RefreshNetHealthOverlay(bool bForceSampleNow = false);

	// --- Host Authority Server RPCs, Privacy-Scoped Ban Sync & Admin Panel UI ---

	/** Return client-cached host ban records synced exclusively to authorized Host/Moderator controllers */
	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority")
	const TArray<FMNA_HostBanRecord>& GetCachedHostBanRecords() const { return CachedHostBanRecords; }

	/** Request an authorized snapshot of the server's HostBanRecords */
	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority")
	void RequestSyncHostBanRecords();

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerRequestSyncHostBanRecords();

	UFUNCTION(Client, Reliable)
	void ClientSyncHostBanRecords(const TArray<FMNA_HostBanRecord>& BanRecords);

	UFUNCTION(Client, Reliable)
	void ClientNotifyHostAdminActionResult(bool bSuccess, const FString& ActionTag, const FString& FeedbackMessage);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|HostAuthority")
	void ServerHostKickPlayer(const FString& TargetStableId, const FString& Reason = TEXT(""));

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|HostAuthority")
	void ServerHostBanPlayer(const FString& TargetStableId, const FString& TargetNickname, const FString& Reason = TEXT(""));

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|HostAuthority")
	void ServerHostUnbanPlayer(const FString& TargetStableId);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|HostAuthority")
	void ServerHostSetPlayerPermissions(const FMNA_PlayerPermissionRecord& UpdatedRecord);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|HostAuthority")
	void ServerHostMutePlayerChat(const FString& TargetStableId, float DurationSeconds);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "MNA|HostAuthority")
	void ServerHostUpdateRoomBaseSettings(const FMNA_RoomBaseSettings& NewSettings);

	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	UMNA_HostAdminWidget* ShowHostAdminPanel(TSubclassOf<UMNA_HostAdminWidget> OverrideClass = nullptr);

	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void HideHostAdminPanel();

	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void ToggleHostAdminPanel();

	UFUNCTION(BlueprintPure, Category = "MNA|UI")
	bool IsHostAdminPanelOpen() const;

	UFUNCTION(BlueprintPure, Category = "MNA|UI")
	UMNA_HostAdminWidget* GetActiveHostAdminWidget() const { return HostAdminWidgetInstance; }

	UFUNCTION(BlueprintPure, Category = "MNA|UI")
	UMNA_MandatoryVoteWidget* GetActiveMandatoryVoteWidget() const;

	UFUNCTION(BlueprintPure, Category = "MNA|Vote")
	bool ShouldShowMandatoryVoteModal() const;

	/** Register an externally created Chat Widget instance (cleanly removes any prior managed instance) */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void RegisterChatWidget(UMNA_ChatWidget* InChatWidget);

	/** Ensure the local Chat Widget is created and added to viewport */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	UMNA_ChatWidget* EnsureChatWidgetCreated(TSubclassOf<UMNA_ChatWidget> OverrideClass = nullptr);

	UFUNCTION(BlueprintPure, Category = "MNA|UI")
	UMNA_ChatWidget* GetActiveChatWidget() const { return ActiveChatWidget; }

	/** Toggle chat input focus */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void ToggleChatInput();

	/** Open chat input box */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void OpenChatInput();

	/** Close chat input box */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void CloseChatInput();

	UFUNCTION(BlueprintPure, Category = "MNA|UI")
	bool IsChatInputActive() const;

	/** Create and display the Lobby HUD overlay and switch to Roaming Lobby Mode */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	UMNA_LobbyHUDWidget* ShowLobbyHUD(TSubclassOf<UMNA_LobbyHUDWidget> OverrideClass = nullptr);

	/** Hide and remove the Lobby HUD overlay */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void HideLobbyHUD();

	UFUNCTION(BlueprintPure, Category = "MNA|UI")
	bool IsLobbyHUDOpen() const;

	/** Check whether the owning controller is currently in the configured Lobby map */
	UFUNCTION(BlueprintPure, Category = "MNA|UI")
	bool IsLobbyLevel() const;

	/** Toggle the free mouse cursor while roaming in the Lobby map (F8) */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void ToggleLobbyCursor();

	UFUNCTION(BlueprintPure, Category = "MNA|UI")
	bool IsLobbyCursorActive() const { return bLobbyCursorActive; }

	/** Show the multiplayer scoreboard overlay (Hold Tab) */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	UMNA_ScoreboardWidget* ShowScoreboard(TSubclassOf<UMNA_ScoreboardWidget> OverrideClass = nullptr);

	/** Hide the multiplayer scoreboard overlay */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void HideScoreboard();

	/** Destroy and clear any active scoreboard instance (e.g. when returning to main menu) */
	UFUNCTION(BlueprintCallable, Category = "MNA|UI")
	void DestroyScoreboardWidget();

	UFUNCTION(BlueprintPure, Category = "MNA|UI")
	bool IsScoreboardOpen() const;

	/** Fired on Server after ServerRegisterClientIdentity updates the PlayerState's StablePlayerId */
	UPROPERTY(BlueprintAssignable, Category = "MNA|Identity")
	FMNA_OnClientIdentityRegisteredOnServer OnClientIdentityRegisteredOnServer;

	/** Fired locally when the mandatory vote modal UI transitions between active and inactive */
	FMNA_OnMandatoryVoteModalStateChangedNative OnMandatoryVoteModalStateChangedNative;

	/** Fired locally when the Host Admin panel opens or closes */
	FMNA_OnHostAdminPanelStateChangedNative OnHostAdminPanelStateChangedNative;

	/** Fired locally when a ServerHost* admin action returns an authoritative success/failure reply */
	FMNA_OnHostAdminActionFeedback OnHostAdminActionFeedback;

	/** Fired locally when authorized HostBanRecords are synced from the server */
	FMNA_OnHostBanRecordsSynced OnHostBanRecordsSynced;

protected:
	virtual void OnRegister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FMNA_UIInputLayerEntry
	{
		FName LayerName;
		bool bUIOnly = false;
		bool bShowCursor = true;
		bool bIgnoreLook = false;
		bool bIgnoreMove = false;
		TWeakObjectPtr<UUserWidget> FocusWidget;
	};

	UMNA_LobbyStateComponent* GetCachedLobbyState() const;
	double GetServerAuthorityTimeSeconds() const;
	FMNA_ChatSpamState& ResolveServerChatSpamState_Authority(const FString& SenderStableId);
	bool CheckSenderNotMuted_Authority(const FString& SenderStableId, double ServerNow, const TCHAR* ActionLabel);

	void HandleServerRegisterClientIdentity_Authority(
		const FString& ClientPermanentGuid,
		const FString& ClientNickname,
		const FString& ProvidedReconnectToken);
	void DisconnectBannedPlayer_Authority(APlayerController* PC, const FString& BanReason);
	void PushHostBanRecordsIfAuthorized_Authority();
	void PushHostBanRecordsToPlayerByStableId_Authority(const FString& TargetStableId);

	void PushUIInputLayerInternal(
		FName LayerName,
		bool bUIOnly,
		bool bShowCursor,
		bool bIgnoreLook,
		bool bIgnoreMove,
		UUserWidget* OptionalFocusWidget = nullptr);
	void ApplyEffectiveUIInputState();
	void RestoreAllUIInputLocksOnEndPlay();

	void SetOnlineStatusInternal_Authority(EMNA_PlayerOnlineStatus NewStatus);
	void StartVoteInternal_Authority(EMNA_VoteType VoteType, const FString& TopicTitle, const FString& TargetPayload);
	void StartMandatoryVoteInternal_Authority(EMNA_VoteType VoteType, const FString& TopicTitle, const FString& TargetPayload);
	bool EvaluateChatSendPermissionAndModeration_Authority(const FString& RawContent, FString& OutSanitizedContent, bool bConsumeRateLimitToken = true);
	bool SanitizeVoteTopicOrNotifyClient_Authority(const FString& RawTopic, const FString& DefaultTopic, FString& OutCleanTopic);

	void TryBindVoteLobbyState();
	void UnbindVoteLobbyState();
	void TryBindLocalSpectatorDelegate();
	void UnbindLocalSpectatorDelegate();
	void SyncMandatoryVoteModalUI(bool bRefreshExistingWidget = false);
	void SyncCoreOverlayWidgets();
	void DestroyCoreOverlayWidgets();
	void SendFeedbackToClient(const FString& FeedbackText);

	bool ParseTargetTokenAndRemainder(
		const FString& RawArgs,
		FString& OutTargetToken,
		FString& OutRemainder,
		bool bIncludeBanRecords = false) const;
	APlayerController* FindPlayerControllerByNameOrStableId(const FString& TargetToken, bool* OutAmbiguous = nullptr) const;
	APlayerState* FindPlayerStateByNameOrStableId(const FString& TargetToken, bool* OutAmbiguous = nullptr) const;

	void HandleServerHostBanRecordsChanged(const TArray<FMNA_HostBanRecord>& BanRecords);
	void HandleServerReconnectTokenIssued(APlayerController* TargetPC, const FString& StablePlayerId, const FString& ReconnectToken);

	UFUNCTION()
	void HandleLobbyVoteSessionUpdated(const FMNA_VoteSessionState& VoteState);

	UFUNCTION()
	void HandleVoteLobbyRosterChanged();

	UFUNCTION()
	void HandleLobbyPhaseChanged(EMNA_LobbyPhase NewPhase);

	UFUNCTION()
	void HandleLocalSpectatorStateChanged(UMNA_LobbyPlayerComponent* PlayerComp, bool bIsSpectating);

	UPROPERTY(Transient)
	TObjectPtr<UMNA_ChatWidget> ActiveChatWidget;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_LobbyHUDWidget> LobbyHUDWidgetInstance;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_ScoreboardWidget> ScoreboardWidgetInstance;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_MandatoryVoteWidget> ActiveMandatoryVoteWidget;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_HostAdminWidget> HostAdminWidgetInstance;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_WorldPingOverlayWidget> WorldPingOverlayWidgetInstance;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_PingRadialWheelWidget> PingRadialWheelWidgetInstance;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_SpectatorHUDWidget> SpectatorHUDWidgetInstance;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_NetHealthWidget> NetHealthWidgetInstance;

	UPROPERTY(Transient)
	TArray<FMNA_HostBanRecord> CachedHostBanRecords;

	mutable TWeakObjectPtr<UMNA_LobbyStateComponent> CachedLobbyState;
	TWeakObjectPtr<UMNA_LobbyStateComponent> BoundVoteLobbyState;
	TWeakObjectPtr<UMNA_LobbyPlayerComponent> BoundLocalLobbyPlayerComp;
	TWeakObjectPtr<APlayerState> LastIdentitySubmittedPlayerState;

	FDelegateHandle HostBanRecordsChangedHandle;
	FDelegateHandle ReconnectTokenIssuedHandle;
	bool bBoundAuthorityLobbyDelegates = false;
	bool bBoundLocalLobbyDelegates = false;

	TArray<FMNA_UIInputLayerEntry> UIInputLayerStack;
	bool bInputStackAppliedIgnoreMove = false;
	bool bInputStackAppliedIgnoreLook = false;

	FMNA_ChatSpamState FallbackServerChatSpamState;
	bool bIdentityHandshakeCompleted = false;
	bool bSentReconnectTokenToClient = false;
	bool bLastSyncedNonEmptyHostBans = false;
	bool bAppliedMandatoryVoteInputLock = false;
	bool bLastNotifiedMandatoryModalActive = false;
	bool bLobbyCursorActive = false;

	double AvailableRateTokens = -1.0;
	double LastTokenRefillTimestamp = 0.0;
	double LastLobbyReadyToggleServerTime = -100.0;
	double LastSpectateToggleServerTime = -100.0;
	double LastSpectatorCycleServerTime = -100.0;
	double LastVoteStartServerTime = -100.0;
	double LastBanSyncRequestServerTime = -100.0;
	float OverlaySyncAccumulator = 0.0f;
};
