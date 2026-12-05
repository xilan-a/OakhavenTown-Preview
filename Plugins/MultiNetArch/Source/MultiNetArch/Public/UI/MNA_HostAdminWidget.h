// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_HostAdminWidget.generated.h"

class UBorder;
class UVerticalBox;
class UHorizontalBox;
class UScrollBox;
class UTextBlock;
class UButton;
class UCheckBox;
class UEditableTextBox;
class UMNA_ChatControllerComponent;
class UMNA_LobbyStateComponent;
class UMNA_HostAdminWidget;

UENUM()
enum class EMNA_HostAdminRowActionType : uint8
{
	ToggleChat,
	TogglePing,
	ToggleVote,
	ToggleModerator,
	TransferHost,
	KickPlayer,
	BanPlayer,
	UnbanPlayer
};

/**
 * Lightweight UObject click router that binds dynamic per-player/per-ban UButton::OnClicked events
 * to a specific TargetStableId without Blueprint dependencies.
 */
UCLASS()
class MULTINETARCH_API UMNA_HostAdminRowActionProxy : public UObject
{
	GENERATED_BODY()

public:
	void Setup(
		UMNA_HostAdminWidget* InOwnerWidget,
		EMNA_HostAdminRowActionType InActionType,
		const FString& InTargetStableId,
		const FString& InTargetNickname);

	UFUNCTION()
	void HandleButtonClicked();

private:
	TWeakObjectPtr<UMNA_HostAdminWidget> OwnerWidget;
	EMNA_HostAdminRowActionType ActionType = EMNA_HostAdminRowActionType::ToggleChat;
	FString TargetStableId;
	FString TargetNickname;
};

/**
 * Pure C++ Host Authority & Room Management Center Widget.
 * Constructed entirely via UWidgetTree with responsive anchors, scrollable settings, and WrapBox action rows.
 * Syncs privacy-scoped blacklist records and awaits authoritative server feedback before confirming room edits.
 */
UCLASS()
class MULTINETARCH_API UMNA_HostAdminWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UMNA_HostAdminWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|UI")
	void RefreshAdminDisplay();

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority|UI")
	bool IsLocalViewerHostOrModerator() const;

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority|UI")
	bool IsLocalViewerStrictHost() const;

	void ExecuteRowAction(
		EMNA_HostAdminRowActionType ActionType,
		const FString& TargetStableId,
		const FString& TargetNickname);

protected:
	virtual void InitializeNativeClassData() override;
	virtual void NativeOnInitialized() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual bool NativeSupportsKeyboardFocus() const override { return true; }
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void EnsureWidgetHierarchyBuilt();
	void BindStaticControlEvents();
	void UnbindStaticControlEvents();
	void TryBindLobbyStateDelegates();
	void UnbindLobbyStateDelegates();
	void TryBindChatControllerDelegates();
	void UnbindChatControllerDelegates();
	void UnregisterRefreshActiveTimer();
	void ClosePanel();
	void SyncDraftSettingsFromReplicated(const FMNA_RoomBaseSettings& SourceSettings, bool bForceOverwrite);
	void RefreshDraftSettingsControls();
	void RebuildOnlinePlayersSection(UMNA_LobbyStateComponent* LobbyState, bool bViewerIsStrictHost, bool bViewerCanManage);
	void RebuildBanListSection(UMNA_LobbyStateComponent* LobbyState, bool bViewerCanManage);
	EActiveTimerReturnType HandleActiveRefreshTimer(double InCurrentTime, float InDeltaTime);

	void HandleHostAdminActionFeedback(bool bSuccess, const FString& ActionTag, const FString& FeedbackMessage);
	void HandleHostBanRecordsSynced(const TArray<FMNA_HostBanRecord>& SyncedBans);

	UFUNCTION()
	void HandleLobbyRosterUpdated();

	UFUNCTION()
	void HandlePlayerPermissionsUpdated(const TArray<FMNA_PlayerPermissionRecord>& UpdatedPermissions);

	UFUNCTION()
	void HandleHostBanListUpdated(const TArray<FMNA_HostBanRecord>& UpdatedBans);

	UFUNCTION()
	void HandleRoomBaseSettingsUpdated(const FMNA_RoomBaseSettings& UpdatedSettings);

	UFUNCTION()
	void HandleCloseButtonClicked();

	UFUNCTION()
	void HandleRoomNameTextChanged(const FText& NewText);

	UFUNCTION()
	void HandleMaxPlayersMinusClicked();

	UFUNCTION()
	void HandleMaxPlayersPlusClicked();

	UFUNCTION()
	void HandleRoomLockedCheckChanged(bool bIsChecked);

	UFUNCTION()
	void HandleAllowVoteCheckChanged(bool bIsChecked);

	UFUNCTION()
	void HandleAllowPingCheckChanged(bool bIsChecked);

	UFUNCTION()
	void HandleHoldLateJoinersCheckChanged(bool bIsChecked);

	UFUNCTION()
	void HandleDeploySpectatorsClicked();

	UFUNCTION()
	void HandleSlowModeMinusClicked();

	UFUNCTION()
	void HandleSlowModePlusClicked();

	UFUNCTION()
	void HandleCountdownMinusClicked();

	UFUNCTION()
	void HandleCountdownPlusClicked();

	UFUNCTION()
	void HandleGraceMinusClicked();

	UFUNCTION()
	void HandleGracePlusClicked();

	UFUNCTION()
	void HandleSaveRoomSettingsClicked();

	UPROPERTY(Transient)
	TObjectPtr<UBorder> BackdropBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HeaderTitleText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> IdentityBadgeBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> IdentityBadgeText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CloseButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> OnlineSectionSummaryText;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> OnlinePlayersScrollBox;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> OnlinePlayersListBox;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> BanSectionSummaryText;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> BanListScrollBox;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> BanListBox;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> SettingsScrollBox;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> RoomNameInputBox;

	UPROPERTY(Transient)
	TObjectPtr<UButton> MaxPlayersMinusButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MaxPlayersValueText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> MaxPlayersPlusButton;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> RoomLockedCheckBox;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> AllowVoteCheckBox;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> AllowPingCheckBox;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> HoldLateJoinersCheckBox;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DeploySpectatorsButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DeploySpectatorsButtonLabel;

	UPROPERTY(Transient)
	TObjectPtr<UButton> SlowModeMinusButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SlowModeValueText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> SlowModePlusButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CountdownMinusButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountdownValueText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CountdownPlusButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> GraceMinusButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> GraceValueText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> GracePlusButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> SaveRoomSettingsButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SaveRoomSettingsButtonLabel;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SettingsStatusText;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMNA_HostAdminRowActionProxy>> OnlineRowActionProxies;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMNA_HostAdminRowActionProxy>> BanRowActionProxies;

	FMNA_RoomBaseSettings DraftRoomSettings;
	bool bDraftInitialized = false;
	bool bDraftDirty = false;
	bool bAwaitingRoomSettingsSaveAck = false;
	bool bPushedFallbackInputLayer = false;
	bool bUpdatingControlsProgrammatically = false;
	FString LastSyncedReplicatedSettingsSignature;
	FString LastRenderedRosterSignature;
	FString LastRenderedBanSignature;
	TWeakObjectPtr<UMNA_LobbyStateComponent> BoundLobbyState;
	TWeakObjectPtr<UMNA_ChatControllerComponent> BoundChatController;
	TSharedPtr<FActiveTimerHandle> ActiveRefreshTimerHandle;
};
