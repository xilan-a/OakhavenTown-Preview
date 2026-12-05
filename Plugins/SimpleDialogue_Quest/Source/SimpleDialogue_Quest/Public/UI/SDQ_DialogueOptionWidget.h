// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SDQ_DialogueOptionWidget.generated.h"

class UDataTable;
class URichTextBlock;
class UButton;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSDQOnOptionSelectedSignature, int32, OptionIndex);

UCLASS()
class SIMPLEDIALOGUE_QUEST_API USDQ_DialogueOptionWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Dialogue|Option")
	FSDQOnOptionSelectedSignature OnOptionSelected;

	UFUNCTION(BlueprintCallable, Category = "Dialogue|Option")
	virtual void SetupOption(const FText& InText, int32 InIndex);

	UFUNCTION(BlueprintCallable, Category = "Dialogue|Option")
	virtual void SetupOptionState(const FText& InText, int32 InIndex, bool bInEnabled, bool bInRead, const FText& InLockedReason);

	UFUNCTION(BlueprintNativeEvent, Category = "Dialogue|Option")
	void OnOptionStateUpdated(bool bInEnabled, bool bInRead, const FText& InLockedReason);

	bool IsOptionEnabled() const { return bOptionEnabled; }
	bool IsOptionRead() const { return bOptionRead; }
	int32 GetOptionIndex() const { return OptionIndex; }
	URichTextBlock* GetOptionText() const { return OptionText.Get(); }
	UButton* GetOptionButton() const { return OptionButton.Get(); }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue|Option", meta = (BindWidget))
	TObjectPtr<URichTextBlock> OptionText;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue|Option", meta = (BindWidget))
	TObjectPtr<UButton> OptionButton;

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|Option|Style")
	TObjectPtr<UDataTable> RichTextStyleSet;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue|Option")
	bool bOptionEnabled = true;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue|Option")
	bool bOptionRead = false;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue|Option")
	FText LockedReason;

	UFUNCTION()
	void HandleOptionClicked();

	UFUNCTION()
	void HandleOptionHovered();

	UFUNCTION()
	void HandleOptionUnhovered();

	virtual void EnsureNativeLayout();
	virtual void ApplyOptionRichTextStyle();
	virtual void ApplyOptionTextLayoutPolicy() const;

	// Allow Blueprint to handle visual changes on hover (e.g. color change)
	UFUNCTION(BlueprintImplementableEvent, Category = "Dialogue|Option")
	void OnOptionHoverStateChanged(bool bIsHovered);

private:
	int32 OptionIndex = -1;
};
