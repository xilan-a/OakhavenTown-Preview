// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SDQ_QuestTrackerWidget.generated.h"

class UTextBlock;
class USDQ_PlayerQuestComponent;
class USDQ_WorldQuestComponent;
class USDQ_QuestAsset;

/**
 * Widget embedded in the player's HUD to show the currently tracked quest.
 */
UCLASS(Abstract)
class SIMPLEDIALOGUE_QUEST_API USDQ_QuestTrackerWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Updates the tracker display with new quest info. */
	UFUNCTION(BlueprintCallable, Category = "Quest Tracker")
	virtual void UpdateTracker(const FText& QuestName, const FText& Directive);

	/** Clears and hides the tracker. */
	UFUNCTION(BlueprintCallable, Category = "Quest Tracker")
	virtual void ClearTracker();

	/** Whether NativeConstruct automatically pins this widget to the top-right viewport anchor. Disable when embedded inside a parent HUD container. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest Tracker|Layout")
	bool bAutoAnchorInViewport = true;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UFUNCTION()
	void HandleTrackedQuestChanged(USDQ_QuestAsset* QuestAsset);

	UFUNCTION()
	void HandleQuestUpdated(USDQ_QuestAsset* QuestAsset);

	UFUNCTION()
	void HandleTrackedDynamicQuestChanged(FGuid TrackedDynamicQuestGuid);

	UFUNCTION()
	void HandleDynamicQuestsChanged(FGuid ChangedQuestId);

	/** Called when the tracker display is refreshed. Allows Blueprints to react to countdown or directive changes. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Quest Tracker")
	void OnTrackerRefreshed(USDQ_QuestAsset* QuestAsset, const FText& FormattedDirective, float RemainingTimeSeconds);

	virtual void RefreshTrackerDisplay();

	/** Attempts to bind PlayerQuestComponent delegates; retries with a timer until PlayerState is ready. */
	void TryBindToPlayerQuestComponent();
	void UnbindFromPlayerQuestComponent();

	/** Attempts to bind WorldQuestComponent delegates; retries with a timer until GameState is replicated. */
	void TryBindToWorldQuestComponent();
	void UnbindFromWorldQuestComponent();

	FTimerHandle PQCBindRetryTimerHandle;
	FTimerHandle WQCBindRetryTimerHandle;
	FTimerHandle TrackerCountdownTimerHandle;

	TWeakObjectPtr<USDQ_PlayerQuestComponent> BoundPQC;
	TWeakObjectPtr<USDQ_WorldQuestComponent> BoundWQC;

	/** Displays the name of the currently tracked quest */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_QuestName;

	/** Displays the current short directive */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_Directive;
};
