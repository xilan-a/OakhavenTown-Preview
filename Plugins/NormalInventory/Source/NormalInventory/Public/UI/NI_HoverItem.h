// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "Data/NI_InventoryItem.h"
#include "NI_HoverItem.generated.h"

class UImage;
class UTextBlock;

UCLASS()
class NORMALINVENTORY_API UNI_HoverItem : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	void SetImageBrush(const FSlateBrush& Brush) const;
	void UpdateStackCount(int32 Count);
	void SetDesiredIconSize(float InSize);
	void ApplyGhostVisualStyle();
	void UpdateCursorPosition();

	FGameplayTag GetItemType() const;
	void SetIsStackable(bool bStacks);
	int32 GetStackCount() const { return StackCount; }
	bool IsStackable() const { return bIsStackable; }
	int32 GetPreviousGridIndex() const { return PreviousGridIndex; }
	void SetPreviousGridIndex(int32 Index) { PreviousGridIndex = Index; }
	UNI_InventoryItem* GetInventoryItem() const { return InventoryItem.Get(); }
	void SetInventoryItem(UNI_InventoryItem* Item) { InventoryItem = Item; }

private:
	void UpdateStackTextScale();

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_Icon;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_StackCount;

	int32 PreviousGridIndex = INDEX_NONE;
	TWeakObjectPtr<UNI_InventoryItem> InventoryItem;
	bool bIsStackable = false;
	int32 StackCount = 0;
	int32 BaseStackFontSize = 12;
	int32 BaseStackOutlineSize = 0;
	int32 AppliedStackFontSize = INDEX_NONE;
	float LastFontAnchorSize = 0.0f;
	float DesiredIconSize = 64.0f;
};
