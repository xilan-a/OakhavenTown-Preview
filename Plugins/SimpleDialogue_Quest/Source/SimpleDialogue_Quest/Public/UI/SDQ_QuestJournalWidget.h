// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SDQ_QuestJournalWidget.generated.h"

class UListView;
class UTextBlock;
class URichTextBlock;
class UButton;
class UImage;
class USDQ_QuestAsset;
class USDQ_QuestListObject;
class USDQ_PlayerQuestComponent;
class USDQ_WorldQuestComponent;

/**
 * Main Quest Panel (Journal) UI.
 * Displays a list of active/completed quests and their details.
 */
UCLASS(Abstract)
class SIMPLEDIALOGUE_QUEST_API USDQ_QuestJournalWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

protected:
	/** Left Panel: Tab Buttons */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UButton> Btn_ActiveQuests;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UButton> Btn_CompletedQuests;

	/** Left Panel: The Quest List */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UListView> ListView_Quests;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> Image_State;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_Stage;

	/** Right Panel: Details */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_DetailName;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_DetailProgress;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<URichTextBlock> Text_DetailDescription;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UButton> Btn_TrackQuest;

	/** UI Events */
	UFUNCTION()
	virtual void OnActiveQuestsClicked();

	UFUNCTION()
	virtual void OnCompletedQuestsClicked();

	UFUNCTION()
	virtual void OnTrackQuestClicked();

	/** Called when a quest is selected in the ListView */
	UFUNCTION()
	virtual void OnQuestSelected(UObject* SelectedItem);

	/** The currently selected quest object in the detail view */
	UPROPERTY(Transient)
	TObjectPtr<USDQ_QuestListObject> CurrentSelectedQuest;

	UFUNCTION()
	virtual void HandleQuestUpdated(USDQ_QuestAsset* QuestAsset);

	UFUNCTION()
	virtual void HandleDynamicQuestsChanged(FGuid ChangedQuestId);

	/** Populates the quest list once for the given tab and selects the preferred static or dynamic quest without double-refreshing. */
	void PopulateQuestList(bool bActiveTab, USDQ_QuestAsset* PreferredSelection = nullptr, const FGuid& PreferredDynamicSelection = FGuid());

	/** Attempts to bind PlayerQuestComponent delegates; retries with a timer until PlayerState is ready. */
	void TryBindToPlayerQuestComponent();
	void UnbindFromPlayerQuestComponent();

	/** Attempts to bind WorldQuestComponent delegates; retries with a timer until GameState is replicated. */
	void TryBindToWorldQuestComponent();
	void UnbindFromWorldQuestComponent();

	FTimerHandle PQCBindRetryTimerHandle;
	FTimerHandle WQCBindRetryTimerHandle;

	TWeakObjectPtr<USDQ_PlayerQuestComponent> BoundPQC;
	TWeakObjectPtr<USDQ_WorldQuestComponent> BoundWQC;

	bool bJournalInitialized = false;
	bool bShowingActiveQuests = true;
};
