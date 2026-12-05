// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "UObject/SoftObjectPath.h"
#include "OC_CodexEntryWidget.generated.h"

class UImage;
class UOC_CodexListObject;
class UOC_CodexSubsystem;
class UTextBlock;
struct FStreamableHandle;

/**
 * Widget used to display a single codex entry in a ListView or TileView.
 * Includes asynchronous thumbnail streaming, race protection, live unlock sync, and proper list entry forwarding.
 */
UCLASS(Abstract)
class OMNICODEX_API UOC_CodexEntryWidget : public UUserWidget, public IUserObjectListEntry
{
	GENERATED_BODY()

public:
	virtual ~UOC_CodexEntryWidget() override;

	virtual bool IsListItemSelectable() const override;

	/**
	 * Filters list items against the active UIPresentation config before feeding them into a ListView/TileView.
	 * Prevents blank grid holes in UTileView when bShowLockedEntriesInUI is false.
	 */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|UI")
	static TArray<UOC_CodexListObject*> FilterVisibleListObjects(const TArray<UOC_CodexListObject*>& InListObjects);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeOnListItemObjectSet(UObject* ListItemObject) override;
	virtual void NativeOnItemSelectionChanged(bool bIsSelected) override;
	virtual void NativeOnEntryReleased() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_EntryName;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_EntryIcon;

private:
	TWeakObjectPtr<UOC_CodexListObject> CurrentListObject;
	TWeakObjectPtr<UOC_CodexSubsystem> BoundCodexSubsystem;
	TSharedPtr<FStreamableHandle> ImageStreamingHandle;
	FSoftObjectPath PendingIconPath;
	uint64 IconRequestId = 0;
	ESlateVisibility CachedUnlockedVisibility = ESlateVisibility::Visible;
	bool bHasCachedUnlockedVisibility = false;

	void RefreshVisualState();
	void CancelIconStreaming();
	void OnIconLoadCompleted(uint64 RequestId, FSoftObjectPath ExpectedIconPath);
	void ResetVisualState();
	void BindCodexSubsystemEvents();
	void UnbindCodexSubsystemEvents();

	UFUNCTION()
	void HandleCodexEntryStateUpdated(UPARAM(meta = (Categories = "Codex")) FGameplayTag EntryTag, bool bIsUnlocked);

	UFUNCTION()
	void HandleCodexStateReset();
};
