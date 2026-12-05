// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "SDQ_QuestListEntryWidget.generated.h"

class UTextBlock;
class UImage;
class USDQ_QuestListObject;

/**
 * Native C++ base class for Quest Journal list view entries (WBP_QuestListEntry).
 */
UCLASS(BlueprintType, Blueprintable)
class SIMPLEDIALOGUE_QUEST_API USDQ_QuestListEntryWidget : public UUserWidget, public IUserObjectListEntry
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnListItemObjectSet(UObject* ListItemObject) override;
	virtual void NativeOnEntryReleased() override;

	UPROPERTY(BlueprintReadOnly, Category = "QuestEntry", meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_QuestTitle;

	UPROPERTY(BlueprintReadOnly, Category = "QuestEntry", meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_QuestProgress;

	UPROPERTY(BlueprintReadOnly, Category = "QuestEntry", meta = (BindWidget))
	TObjectPtr<UImage> Image_TrackingBadge;

	UPROPERTY(BlueprintReadOnly, Category = "QuestEntry", meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_TrackingNumber;

	void EnsureDefaultWidgetTree();
	void ResetEntryDisplay();
};
