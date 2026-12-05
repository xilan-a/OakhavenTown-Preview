// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_MandatoryVoteWidget.generated.h"

class UBorder;
class UVerticalBox;
class UHorizontalBox;
class UScrollBox;
class UTextBlock;
class UButton;
class UMNA_LobbyStateComponent;

/**
 * Pure C++ Full-Screen Mandatory Pause Blocking Vote Modal Widget.
 * Constructed entirely via UWidgetTree with zero Blueprint dependency.
 * Permits keyboard/gamepad navigation and confirm keys while blocking modal bypass hotkeys,
 * and updates live via Slate Active Timer even while UWorld::IsPaused() is true.
 */
UCLASS()
class MULTINETARCH_API UMNA_MandatoryVoteWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UMNA_MandatoryVoteWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "MNA|Vote|UI")
	virtual void RefreshVoteDisplay();

	UFUNCTION(BlueprintPure, Category = "MNA|Vote|UI")
	bool HasLocalPlayerVoted() const;

	UFUNCTION(BlueprintPure, Category = "MNA|Vote|UI")
	FString GetDisplayedTopicText() const;

	UFUNCTION(BlueprintPure, Category = "MNA|Vote|UI")
	FString GetDisplayedProgressText() const;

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
	virtual FReply NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	/** Extension hook invoked once during NativeConstruct (before action buttons) for C++ subclasses */
	virtual void ExtendCardContent(UVerticalBox* InCardVBox) {}

	/** Extension hook invoked during RefreshVoteDisplay so C++ subclasses can refresh custom widgets from VoteState */
	virtual void RefreshCustomVoteContent(const FMNA_VoteSessionState& VoteState) {}

	void EnsureWidgetHierarchyBuilt();
	void TryBindLobbyStateDelegates();
	void UnbindLobbyStateDelegates();
	void SubmitLocalVote(bool bApprove);

	UPROPERTY(Transient)
	TObjectPtr<UBorder> BackdropBorder;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> CardVBox;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> CustomExtensionBox;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WarningBadgeText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TopicTextBlock;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InitiatorTextBlock;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> RuleTextBlock;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ProgressTextBlock;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> VoterListScrollBox;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> VoterListBox;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LocalVoteStatusTextBlock;

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> ButtonRow;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ApproveButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ApproveButtonLabel;

	UPROPERTY(Transient)
	TObjectPtr<UButton> RejectButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> RejectButtonLabel;

private:
	static bool IsAllowedNavigationOrConfirmKey(const FKey& Key);
	void UnregisterRefreshActiveTimer();
	EActiveTimerReturnType HandleActiveRefreshTimer(double InCurrentTime, float InDeltaTime);

	UFUNCTION()
	void HandleVoteSessionUpdated(const FMNA_VoteSessionState& VoteState);

	UFUNCTION()
	void HandleLobbyRosterChanged();

	UFUNCTION()
	void HandleApproveButtonClicked();

	UFUNCTION()
	void HandleRejectButtonClicked();

	FString CachedDisplayedTopicText;
	FString CachedDisplayedProgressText;
	FString LastHeaderSnapshot;
	FString LastVoterListSnapshot;
	int32 PendingSubmittedVoteId = 0;
	bool bCardContentExtended = false;
	TWeakObjectPtr<UMNA_LobbyStateComponent> BoundLobbyState;
	TSharedPtr<FActiveTimerHandle> ActiveRefreshTimerHandle;
};
