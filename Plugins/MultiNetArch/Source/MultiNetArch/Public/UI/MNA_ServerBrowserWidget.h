// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/MNA_SessionTypes.h"
#include "Widgets/Input/SButton.h"
#include "MNA_ServerBrowserWidget.generated.h"

class SBorder;
class SBox;
class SScrollBox;
class SVerticalBox;
class STextBlock;
class SEditableTextBox;
class UMNA_LobbyStateComponent;
class UMNA_SessionSubsystem;

UENUM(BlueprintType)
enum class EMNA_ServerBrowserPanelMode : uint8
{
	Browser UMETA(DisplayName = "Server Browser"),
	Lobby UMETA(DisplayName = "Lobby Roster")
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMNA_OnBrowserSimpleEventSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnBrowserStatusChangedSignature, const FText&, StatusText);

/**
 * Pure C++ / Slate-constructed Multiplayer Server Browser & Pre-Game Lobby Panel Widget.
 * Encapsulates session creation, session discovery, joining, ready toggling, match starting, and leaving,
 * reading default map paths and max player counts from UMNA_DeveloperSettings::GetActiveConfig().
 */
UCLASS()
class MULTINETARCH_API UMNA_ServerBrowserWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	explicit UMNA_ServerBrowserWidget(const FObjectInitializer& ObjectInitializer);

	/** Switch between Server Browser mode and Pre-Game Lobby Roster mode */
	UFUNCTION(BlueprintCallable, Category = "MNA|Lobby|UI")
	void SetPanelMode(EMNA_ServerBrowserPanelMode InMode);

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby|UI")
	EMNA_ServerBrowserPanelMode GetPanelMode() const { return CurrentMode; }

	/** Optional overrides for LobbyMapPath and GameMapPath (defaults to UMNA_DeveloperSettings::GetActiveConfig()) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Lobby|UI")
	void SetMapPathsOverride(const FString& InLobbyMapPath, const FString& InGameMapPath);

	/** Configure whether Host/Find session calls advertise over LAN (overrides automatic OnlineSubsystem detection) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Lobby|UI")
	void SetUseLAN(bool bInUseLAN);

	UFUNCTION(BlueprintPure, Category = "MNA|Lobby|UI")
	bool IsUsingLAN() const { return ResolveEffectiveUseLAN(); }

	/** Refresh the currently displayed panel */
	UFUNCTION(BlueprintCallable, Category = "MNA|Lobby|UI")
	void RefreshBrowserUI();

	/** Check whether the current world/session state should open directly in Lobby Roster mode */
	UFUNCTION(BlueprintPure, Category = "MNA|Lobby|UI", meta = (WorldContext = "WorldContextObject"))
	static bool ShouldOpenInLobbyMode(const UObject* WorldContextObject);

	/** Fired when the user clicks the Back button in Browser mode */
	UPROPERTY(BlueprintAssignable, Category = "MNA|Lobby|UI")
	FMNA_OnBrowserSimpleEventSignature OnBackRequested;

	/** Fired on the host before StartLobbyGame travels so the host project can queue any pending save slot */
	UPROPERTY(BlueprintAssignable, Category = "MNA|Lobby|UI")
	FMNA_OnBrowserSimpleEventSignature OnBeforeStartLobbyGame;

	/** Fired when hosting a lobby succeeds and transitions into Roaming Lobby HUD mode */
	UPROPERTY(BlueprintAssignable, Category = "MNA|Lobby|UI")
	FMNA_OnBrowserSimpleEventSignature OnLobbyHostedSuccess;

	/** Fired whenever the status message changes */
	UPROPERTY(BlueprintAssignable, Category = "MNA|Lobby|UI")
	FMNA_OnBrowserStatusChangedSignature OnStatusMessageChanged;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** Configurable default LAN advertisement preference (also readable via INI or overridden by SetUseLAN) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Lobby|UI")
	bool bUseLAN = false;

private:
	struct FActionButtonRefs
	{
		TSharedPtr<SButton> Button;
		TSharedPtr<SBorder> AccentBar;
		TSharedPtr<STextBlock> LabelText;
	};

	void RebuildBrowserModeContent();
	void RebuildLobbyModeContent();
	void RefreshLobbyModeInPlace(bool bForceRebuildRoster = false);
	void UpdateCountdownBannerInPlace();
	void UpdateBrowserAsyncButtonsState();
	void ApplyActionButtonVisualState(const FActionButtonRefs& Refs, bool bEnabled, const FText* OptionalNewLabel = nullptr) const;
	TSharedRef<SWidget> MakeActionButton(const FText& Label, FOnClicked OnClicked, bool bEnabled = true, FActionButtonRefs* OutRefs = nullptr) const;

	void TryBindLobbyStateDelegates();
	void UnbindLobbyStateDelegates();
	void BeginAsyncSessionOp();
	void EndAsyncSessionOp();
	void HandleAsyncOpTimeout();

	void HandlePasswordTextChanged(const FText& NewText);
	FReply HandleHostLobbyClicked();
	FReply HandleRefreshLobbiesClicked();
	FReply HandleJoinLobbyClicked(int32 ResultIndex);
	FReply HandleBackButtonClicked();
	FReply HandleToggleReadyClicked();
	FReply HandleStartLobbyGameClicked();
	FReply HandleCancelCountdownClicked();
	FReply HandleLeaveLobbyClicked();

	UFUNCTION()
	void HandleLobbyPhaseChanged(EMNA_LobbyPhase NewPhase);

	UFUNCTION()
	void HandleLobbyRosterChanged();

	UFUNCTION()
	void HandleLobbyCountdownChanged(int32 RemainingSeconds);

	UFUNCTION()
	void HandleHostSessionComplete(bool bSuccess);

	UFUNCTION()
	void HandleFindSessionsComplete(const TArray<FMNA_SessionSearchResult>& Results, bool bSuccess);

	UFUNCTION()
	void HandleJoinSessionComplete(bool bSuccess);

	UFUNCTION()
	void HandleDestroySessionComplete(bool bSuccess);

	void SetStatusMessage(const FText& InStatus);
	void TravelToLobbyMap();

	FString ResolveEffectiveLobbyMapPath() const;
	FString ResolveEffectiveGameMapPath() const;
	int32 ResolveEffectiveMaxPlayers() const;
	bool ResolveEffectiveUseLAN() const;
	bool IsHostAuthority() const;
	bool IsLocalPlayerReady() const;
	UMNA_SessionSubsystem* GetSessionSubsystem() const;

	EMNA_ServerBrowserPanelMode CurrentMode = EMNA_ServerBrowserPanelMode::Browser;
	FString OverrideLobbyMapPath;
	FString OverrideGameMapPath;
	FString PendingPasswordInput;
	FString LastLobbyRosterSignature;
	FText CurrentStatusText;
	bool bHasExplicitLANOverride = false;
	bool bAsyncSessionOpInFlight = false;
	bool bReturnToLobbyAfterDestroy = false;

	TWeakObjectPtr<UMNA_LobbyStateComponent> BoundLobbyState;

	TSharedPtr<SVerticalBox> RootContentBox;
	TSharedPtr<SBorder> StatusBannerBorder;
	TSharedPtr<STextBlock> StatusTextBlock;
	TSharedPtr<SEditableTextBox> PasswordInputBox;

	// Browser mode button refs for async lock updates without full page teardown
	FActionButtonRefs BrowserHostButtonRefs;
	FActionButtonRefs BrowserRefreshButtonRefs;
	TArray<TPair<FActionButtonRefs, bool>> BrowserJoinButtonRefs;

	// Lobby mode persistent widget refs for partial in-place refresh
	TSharedPtr<SBorder> LobbyCountdownBannerBorder;
	TSharedPtr<STextBlock> LobbyCountdownBannerText;
	TSharedPtr<SScrollBox> LobbyRosterScrollBox;
	TSharedPtr<SVerticalBox> LobbyRosterContainer;
	TSharedPtr<SBox> LobbyReadyButtonContainer;
	TSharedPtr<SBox> LobbyStartButtonContainer;
	TSharedPtr<SBox> LobbyCancelCountdownButtonContainer;
	FActionButtonRefs LobbyReadyButtonRefs;
	FActionButtonRefs LobbyStartButtonRefs;
	FActionButtonRefs LobbyCancelCountdownButtonRefs;

	FTimerHandle DeferredBindLobbyStateTimerHandle;
	FTimerHandle CountdownStatusTimerHandle;
	FTimerHandle AsyncOpSafetyTimerHandle;
	FTimerHandle LeaveLobbySafetyTimerHandle;
};
