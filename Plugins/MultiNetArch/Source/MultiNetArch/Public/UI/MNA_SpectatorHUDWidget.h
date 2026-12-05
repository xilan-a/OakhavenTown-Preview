// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MNA_SpectatorHUDWidget.generated.h"

class SBorder;
class STextBlock;
class SButton;
class UMNA_ChatControllerComponent;
class UMNA_LobbyPlayerComponent;
class UMNA_LobbyStateComponent;

/**
 * Core Top-Center Spectator & Late-Join Deployment HUD Banner Widget.
 * Event-driven via UMNA_LobbyStateComponent and UMNA_LobbyPlayerComponent delegates with a low-frequency timer fallback.
 * Top-level widget remains SelfHitTestInvisible while only OuterBannerBorder collapses so it never stalls in Collapsed state.
 */
UCLASS()
class MULTINETARCH_API UMNA_SpectatorHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UMNA_SpectatorHUDWidget(const FObjectInitializer& ObjectInitializer);

	/** Headless-safe state application used by both live updates and automation tests */
	void ApplySpectatorViewState(
		bool bInIsSpectating,
		bool bInWaitingForLateJoinDeploy,
		const FString& InTargetNickname,
		bool bInViewerCanDeploy,
		int32 InWaitingSpectatorCount);

	/** Poll owning player & lobby state immediately */
	void RefreshFromWorldState();

	const FString& GetDisplayedSpectatorHeaderText() const { return CachedHeaderText; }
	const FString& GetDisplayedSpectatorSublineText() const { return CachedSublineText; }
	bool IsShowingSpectatorBanner() const { return bBannerVisible; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	void TryBindStateDelegates();
	void UnbindStateDelegates();
	void HandleFallbackRefreshTimer();

	UFUNCTION()
	void HandleLobbyRosterChanged();

	UFUNCTION()
	void HandleLocalSpectatorStateChanged(UMNA_LobbyPlayerComponent* PlayerComp, bool bIsSpectating);

	UMNA_ChatControllerComponent* ResolveOwningChatController() const;
	FReply HandlePrevTeammateClicked();
	FReply HandleNextTeammateClicked();
	FReply HandleExitSpectatorClicked();
	FReply HandleDeployWaitingClicked();
	void SyncSlateWidgets();

	TSharedPtr<SBorder> OuterBannerBorder;
	TSharedPtr<STextBlock> HeaderTextBlock;
	TSharedPtr<STextBlock> SublineTextBlock;
	TSharedPtr<SButton> PrevTeammateButton;
	TSharedPtr<SButton> NextTeammateButton;
	TSharedPtr<SButton> ExitSpectatorButton;
	TSharedPtr<SButton> DeployWaitingButton;
	TSharedPtr<STextBlock> DeployButtonLabel;

	TWeakObjectPtr<UMNA_LobbyStateComponent> BoundLobbyState;
	TWeakObjectPtr<UMNA_LobbyPlayerComponent> BoundLocalLobbyPlayer;
	FTimerHandle FallbackRefreshTimerHandle;

	FString CachedHeaderText;
	FString CachedSublineText;
	FString CachedDeployLabelText;
	bool bCachedIsSpectating = false;
	bool bCachedWaitingForDeploy = false;
	bool bCachedViewerCanDeploy = false;
	int32 CachedWaitingCount = 0;
	bool bBannerVisible = false;
};
