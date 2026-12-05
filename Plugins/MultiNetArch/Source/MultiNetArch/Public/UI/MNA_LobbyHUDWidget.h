// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_LobbyHUDWidget.generated.h"

class UScrollBox;
class UVerticalBox;
class UTextBlock;
class UButton;
class UMNA_LobbyStateComponent;

/**
 * Pure C++ / Slate-constructed Multiplayer Lobby Overlay HUD Widget.
 * Event-driven via UMNA_LobbyStateComponent delegates (zero per-frame rebuild overhead):
 * - Displays room header, player count, and live countdown status
 * - Displays scrollable player roster with room Host/Member badge, formatted short StableId, and Ready status
 * - Provides Ready/Unready toggle, Start Game / Cancel Countdown for Host, and async session-safe Leave Lobby
 */
UCLASS()
class MULTINETARCH_API UMNA_LobbyHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UMNA_LobbyHUDWidget(const FObjectInitializer& ObjectInitializer);

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UFUNCTION(BlueprintCallable, Category = "MNA|Lobby|UI")
	void RefreshLobbyUI();

	/** Customize the displayed cursor-toggle hotkey label (defaults to "F8") */
	UFUNCTION(BlueprintCallable, Category = "MNA|Lobby|UI")
	void SetCursorToggleKeyDisplayName(const FText& InKeyName);

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MNA|Lobby|UI")
	FText CursorToggleKeyDisplayName;

private:
	void TryBindLobbyStateDelegates();
	void UnbindLobbyStateDelegates();
	void UpdateCountdownStatusText(int32 RemainingSeconds);
	void HandleCountdownTick();
	void TravelAfterLeaveLobby();

	UFUNCTION()
	void HandleLobbyPhaseChanged(EMNA_LobbyPhase NewPhase);

	UFUNCTION()
	void HandleLobbyRosterChanged();

	UFUNCTION()
	void HandleLobbyCountdownChanged(int32 RemainingSeconds);

	UFUNCTION()
	void HandleReadyButtonClicked();

	UFUNCTION()
	void HandleStartGameButtonClicked();

	UFUNCTION()
	void HandleLeaveLobbyButtonClicked();

	UFUNCTION()
	void HandleDestroySessionComplete(bool bSuccess);

	UPROPERTY()
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY()
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY()
	TObjectPtr<UScrollBox> PlayerListScrollBox;

	UPROPERTY()
	TObjectPtr<UVerticalBox> PlayerListBox;

	UPROPERTY()
	TObjectPtr<UButton> ReadyButton;

	UPROPERTY()
	TObjectPtr<UTextBlock> ReadyButtonText;

	UPROPERTY()
	TObjectPtr<UButton> StartGameButton;

	UPROPERTY()
	TObjectPtr<UTextBlock> StartGameButtonText;

	UPROPERTY()
	TObjectPtr<UButton> LeaveLobbyButton;

	TWeakObjectPtr<UMNA_LobbyStateComponent> BoundLobbyState;
	FTimerHandle DeferredBindTimerHandle;
	FTimerHandle CountdownTickTimerHandle;
	FTimerHandle LeaveLobbySafetyTimerHandle;
	bool bLeavingLobbyAfterDestroy = false;
};
