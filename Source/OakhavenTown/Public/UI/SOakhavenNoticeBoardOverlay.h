// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class APlayerController;
class SButton;
class SEditableTextBox;
class SScrollBox;
class STextBlock;
class SVerticalBox;
class SWidget;
class SWidgetSwitcher;
class USDQ_PlayerQuestComponent;
class USDQ_WorldQuestComponent;
struct FSDQ_DynamicQuestEntry;

template <typename NumericType>
class SSpinBox;

DECLARE_DELEGATE(FOakhavenOnNoticeBoardOverlayClosed);

/** Active tab selection for the Oakhaven Town Notice Board modal overlay. */
enum class EOakhavenNoticeBoardTab : uint8
{
	Bounties = 0,
	Commissions = 1,
	PublishQuest = 2
};

/**
 * Pure C++ Slate 3-Tab Town Notice Board Overlay (`TownNoticeBoard_01` / `F`-key interaction).
 *
 * Tabs:
 *  1) 【悬赏通缉】 Official Town Guard wanted bounties (accept / turn in / track)
 *  2) 【城镇委托】 Public NPC & Player commissions (accept / turn in / cancel / abandon / track)
 *  3) 【发布新委托】 Player quest authoring form -> `USDQ_PlayerQuestComponent::Server_RequestPublishDynamicQuest`
 *
 * Strictly pure Slate (no UMG optional widget bindings); Escape or close button cleanly restores gameplay input.
 */
class OAKHAVENTOWN_API SOakhavenNoticeBoardOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SOakhavenNoticeBoardOverlay)
		: _BoardId(TEXT("TownNoticeBoard_01"))
		, _InitialTab(EOakhavenNoticeBoardTab::Bounties)
	{}
		SLATE_ARGUMENT(TWeakObjectPtr<APlayerController>, OwningPlayerController)
		SLATE_ARGUMENT(TWeakObjectPtr<USDQ_WorldQuestComponent>, WorldQuestComponent)
		SLATE_ARGUMENT(TWeakObjectPtr<USDQ_PlayerQuestComponent>, PlayerQuestComponent)
		SLATE_ARGUMENT(FName, BoardId)
		SLATE_ARGUMENT(FName, LocalPlayerEntityId)
		SLATE_ARGUMENT(FText, LocalPlayerDisplayName)
		SLATE_ARGUMENT(EOakhavenNoticeBoardTab, InitialTab)
		SLATE_EVENT(FOakhavenOnNoticeBoardOverlayClosed, OnRequestClose)
	SLATE_END_ARGS()

	virtual ~SOakhavenNoticeBoardOverlay() override;

	void Construct(const FArguments& InArgs);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	/** Switches active tab and refreshes displayed quest lists. */
	void SelectTab(EOakhavenNoticeBoardTab NewTab);

	/** Re-queries `USDQ_WorldQuestComponent` and rebuilds the bounty & commission card lists. */
	void RefreshBoardEntries();

	EOakhavenNoticeBoardTab GetSelectedTab() const { return ActiveTab; }
	FName GetBoardId() const { return BoardId; }
	int32 GetDisplayedBountyCount() const { return CachedBountyCount; }
	int32 GetDisplayedCommissionCount() const { return CachedCommissionCount; }
	const FString& GetLastFeedbackBannerText() const { return LastFeedbackText; }

private:
	TSharedRef<SWidget> BuildTabBar();
	TSharedRef<SWidget> BuildBountiesTab();
	TSharedRef<SWidget> BuildCommissionsTab();
	TSharedRef<SWidget> BuildPublishTab();
	TSharedRef<SWidget> BuildQuestCard(const FSDQ_DynamicQuestEntry& Entry, bool bBountyAccent);

	void RefreshTabVisuals();
	void RefreshPublishCategoryVisuals();
	void RebuildQuestListWidgets();
	void BindWorldQuestDelegates();
	void UnbindWorldQuestDelegates();
	void HandleWorldDynamicQuestsChanged(const FGuid& ChangedQuestId);
	void HandlePlayerQuestActionFeedback(const FGuid& QuestId, bool bSucceeded, const FString& FeedbackMessage);

	FReply HandleAcceptQuestClicked(FGuid QuestId);
	FReply HandleTurnInQuestClicked(FGuid QuestId);
	FReply HandleCancelOrAbandonClicked(FGuid QuestId);
	FReply HandleTrackQuestClicked(FGuid QuestId);
	FReply HandlePublishSubmitClicked();
	FReply HandleCloseClicked();

	void SetFeedbackBanner(const FString& InMessage, const FLinearColor& InColor);

	TWeakObjectPtr<APlayerController> OwningPlayerController;
	TWeakObjectPtr<USDQ_WorldQuestComponent> WorldQuestComponent;
	TWeakObjectPtr<USDQ_PlayerQuestComponent> PlayerQuestComponent;
	FName BoardId = TEXT("TownNoticeBoard_01");
	FName LocalPlayerEntityId = NAME_None;
	FText LocalPlayerDisplayName;
	FOakhavenOnNoticeBoardOverlayClosed OnRequestClose;

	EOakhavenNoticeBoardTab ActiveTab = EOakhavenNoticeBoardTab::Bounties;
	uint8 PublishCategoryIndex = 0; // 0=ItemDelivery, 1=SocialOrIntel, 2=GeneralCommission

	TSharedPtr<SWidgetSwitcher> TabSwitcher;
	TSharedPtr<SButton> BountiesTabButton;
	TSharedPtr<SButton> CommissionsTabButton;
	TSharedPtr<SButton> PublishTabButton;
	TSharedPtr<SVerticalBox> BountiesListBox;
	TSharedPtr<SVerticalBox> CommissionsListBox;

	TSharedPtr<SEditableTextBox> PublishTitleBox;
	TSharedPtr<SEditableTextBox> PublishTargetBox;
	TSharedPtr<SEditableTextBox> PublishItemQueryBox;
	TSharedPtr<SEditableTextBox> PublishDescriptionBox;
	TSharedPtr<SSpinBox<int32>> PublishQuantitySpinBox;
	TSharedPtr<SSpinBox<int32>> PublishRewardGoldSpinBox;
	TSharedPtr<SButton> CategoryItemDeliveryButton;
	TSharedPtr<SButton> CategorySocialIntelButton;
	TSharedPtr<SButton> CategoryGeneralButton;

	TSharedPtr<STextBlock> FeedbackBannerText;
	FString LastFeedbackText;
	FDelegateHandle DynamicQuestsChangedHandle;
	FDelegateHandle PlayerQuestFeedbackHandle;
	int32 CachedBountyCount = 0;
	int32 CachedCommissionCount = 0;
	bool bAwaitingPublishResult = false;
};
