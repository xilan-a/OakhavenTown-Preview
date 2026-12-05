// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Settings/MNA_ConfigDataAsset.h"
#include "Actors/MNA_LevelTestActors.h"
#include "MNA_LevelPlayerController.generated.h"

class AMNA_LevelArenaBuilder;
class UMNA_ChatControllerComponent;
class UMNA_LevelHUDWidget;
class UMNA_LevelControlCenterWidget;

/**
 * MultiNetArch 10-Station Bidirectional Guided Playtest Hall PlayerController.
 * Mounts UMNA_ChatControllerComponent (including UMNA_MandatoryVoteWidget), sets bShouldPerformFullTickWhenPaused = true,
 * implements real multi-window PIE disconnect and one-click `[F6]` reconnect via UMNA_LevelShowcaseSubsystem,
 * enforces Fail-Closed server authority & rate limits on showcase RPCs, and blocks gameplay inputs during modal UIs.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AMNA_LevelPlayerController();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PawnLeavingGame() override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void UpdateRotation(float DeltaTime) override;

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	UMNA_ChatControllerComponent* GetChatControllerComponent() const { return MNAChatControllerComponent; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	UMNA_LevelHUDWidget* GetShowcaseHUDWidget() const { return ShowcaseHUDWidget; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	UMNA_LevelControlCenterWidget* GetControlCenterWidget() const { return ControlCenterWidget; }

	/** Cached weak lookup for AMNA_LevelArenaBuilder (eliminates repeated TActorIterator scans) */
	AMNA_LevelArenaBuilder* GetCachedArenaBuilder() const;

	/** True when any blocking modal UI, chat input, lobby HUD, host admin panel, radial wheel, or mandatory vote is active */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	bool IsGameplayHotkeyBlocked() const;

	/** Open or close the Full-Screen Settings & Playtest Guide Control Center UI */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void ToggleControlCenterUI();

	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void SetControlCenterUIOpen(bool bOpen);

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase|UI")
	bool IsControlCenterUIOpen() const { return bIsControlCenterOpen; }

	/** Open or close the Host Supreme Authority Admin Panel (`快捷键 H`) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void ToggleHostAdminUI();

	/** Switch directly from Control Center to the Host Supreme Authority Admin Panel */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void OpenHostAdminFromControlCenter();

	/** Whether this controller currently holds strict Host permission to mutate global settings */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	bool HasLocalHostSettingsPrivilege() const;

	/** Currently selected 3D Ping semantic type (`[1]~[5]` switches type ONLY; `[G]` places it) */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	EMNA_PingType GetSelectedPingType() const { return SelectedPingType; }

	/** Switch `SelectedPingType` ONLY without placing a ping in the world */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	void SelectPingTypeOnly(EMNA_PingType InPingType);

	/** Raycast from view and place the currently selected ping type (`[G]` / `MiddleMouseButton`) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	bool PlaceSelectedPingFromView();

	static FString GetNumberedPingTypeBadge(EMNA_PingType InPingType);

	/** Teleport the player to one of the 10 bidirectional playtest stations (0..9) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	void RequestTeleportToZone(int32 ZoneIndex);

	/** Execute an interactive console action on real connected player windows */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	void RequestExecuteConsoleAction(EMNA_LevelConsoleAction Action, AMNA_LevelActionConsole* SourceConsole = nullptr);

	/** Trigger real client disconnect while keeping the window inside the current showcase map for [F6] reconnect */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	void TriggerRealClientDisconnect(bool bRearStationDisconnect = false);

	/** One-click [F6] reconnect back to the remembered server endpoint */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	void ReconnectToLastServer();

	/** Check whether this window is currently in the standalone disconnected preview state awaiting [F6] reconnect */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	bool IsInDisconnectedStandaloneState() const;

	/** Resolve the remembered server host (dynamically captured from ServerConnection->URL.Host) */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	FString ResolveSavedServerHost() const;

	/** Resolve the remembered server port (e.g. 17777 in PIE or 7777 in standalone) */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	int32 ResolveSavedServerPort() const;

	/** Format Host:Port endpoint for HUD display */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	FString FormatSavedServerEndpoint() const;

	void ConfigureDisconnectedStandaloneState(int32 InSavedPort, int32 InSavedPIEInstance, const FString& InSavedHost = TEXT(""));

	/** Submit a modified FMNA_FeatureConfig to Server authority (clients wait for replicated authority update) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	void ApplyLiveFeatureConfigOverride(const FMNA_FeatureConfig& NewConfig);

	/** Request resetting FMNA_FeatureConfig to DeveloperSettings default on Server authority */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	void ResetLiveFeatureConfigToDefault();

	/** Request setting showcase weak-network preset on Server authority via AMNA_LevelGameState */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	void RequestSetShowcaseNetSimPreset(EMNA_NetSimPreset NewPreset);

	/** Latest action feedback message displayed on the HUD */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	const FString& GetLastActionFeedback() const { return LastActionFeedback; }

	void SetLastActionFeedback(const FString& InFeedback);

	/** Sanitize numeric ranges, NaN/Inf, array caps, and path safety of an incoming FMNA_FeatureConfig */
	static void SanitizeFeatureConfig(FMNA_FeatureConfig& InOutConfig);

	/** True when an action must only execute locally on the client and never enter ServerExecuteConsoleAction */
	static bool IsClientLocalOnlyConsoleAction(EMNA_LevelConsoleAction Action);

	/** True when a server console action is also exposed as a remote quick-action button in the Control Center */
	static bool IsGlobalControlCenterServerAction(EMNA_LevelConsoleAction Action);

	// --- Server / Client RPCs ---

	UFUNCTION(Client, Reliable)
	void ClientRememberServerEndpoint(int32 InServerPort);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerExecuteConsoleAction(EMNA_LevelConsoleAction Action);

	UFUNCTION(Client, Reliable)
	void ClientReceiveConsoleActionResult(EMNA_LevelConsoleAction Action, const FString& ReportText, bool bSuccess);

	/** Dedicated showcase feedback/rejection notification RPC (never overwrites 3D console widgets) */
	UFUNCTION(Client, Reliable)
	void ClientNotifyShowcaseFeedback(const FString& FeedbackMessage, bool bIsSuccess);

	/** Authoritative station teleport by ZoneIndex (looks up authoritative landing transform from GetZoneDescriptors) */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerTeleportToZone(int32 ZoneIndex);

	/** Legacy signature retained for compatibility; validates against authoritative ZoneDescriptors and enforces collision */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerTeleportToLocation(FVector TargetLocation, FRotator TargetRotation, const FString& ZoneTitle);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerApplyFeatureConfigOverride(const FMNA_FeatureConfig& NewConfig);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerResetFeatureConfigOverride();

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerSetShowcaseNetSimPreset(EMNA_NetSimPreset NewPreset);

protected:
	bool IsMandatoryVoteLockActive() const;
	bool HasServerHostSettingsPrivilege_Authority(bool bAlwaysRequireStrictHost = false) const;
	bool TryExecuteAuthoritativeTeleportToZone(int32 ZoneIndex);
	void RefreshRememberedServerEndpoint();
	void CancelActiveSprintOnPawn();

	void HandleInteractPressed();
	void HandlePlacePingPressed();
	void HandleCyclePingTypePressed();
	void HandlePingType1Pressed() { SelectPingTypeOnly(EMNA_PingType::Location); }
	void HandlePingType2Pressed() { SelectPingTypeOnly(EMNA_PingType::Danger); }
	void HandlePingType3Pressed() { SelectPingTypeOnly(EMNA_PingType::Item); }
	void HandlePingType4Pressed() { SelectPingTypeOnly(EMNA_PingType::Help); }
	void HandlePingType5Pressed() { SelectPingTypeOnly(EMNA_PingType::Acknowledge); }
	void HandleToggleControlCenterPressed();
	void HandleToggleHostAdminPressed();
	void HandleScoreboardPressed();
	void HandleScoreboardReleased();
	void HandleChatPressed();
	void HandleToggleReadyPressed();
	void HandleToggleAFKPressed();
	void HandleVoteYesPressed();
	void HandleVoteNoPressed();
	void HandleToggleLobbyHUDPressed();
	void HandleToggleLobbyCursorPressed();
	void HandleReconnectHotkeyPressed();
	void HandleRadialPingWheelPressed();
	void HandleRadialPingWheelReleased();
	void HandleToggleSpectatorPressed();
	void HandleSpectatorPrevTargetPressed();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_ChatControllerComponent> MNAChatControllerComponent;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_LevelHUDWidget> ShowcaseHUDWidget;

	UPROPERTY(Transient)
	TObjectPtr<UMNA_LevelControlCenterWidget> ControlCenterWidget;

private:
	mutable TWeakObjectPtr<AMNA_LevelArenaBuilder> CachedArenaBuilder;

	bool bIsControlCenterOpen = false;
	bool bLocalDisconnectedStandalone = false;
	FString SavedServerHost;
	int32 SavedServerPort = 0;
	FString SavedMapPath;
	int32 SavedPIEInstanceIndex = INDEX_NONE;
	EMNA_PingType SelectedPingType = EMNA_PingType::Location;
	FString LastActionFeedback;

	float EndpointRefreshAccumulator = 0.0f;
	double LastConsoleActionServerTime = -100.0;
	double LastTeleportServerTime = -100.0;
	double LastConfigOverrideServerTime = -100.0;
};
