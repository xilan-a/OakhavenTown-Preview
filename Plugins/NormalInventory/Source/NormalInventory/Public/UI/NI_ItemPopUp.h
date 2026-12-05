// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "NI_ItemPopUp.generated.h"

class UButton;
class USlider;
class UTextBlock;
class USizeBox;

DECLARE_DYNAMIC_DELEGATE_TwoParams(FPopUpMenuSplit, int32, SplitAmount, int32, Index);
DECLARE_DYNAMIC_DELEGATE_OneParam(FPopUpMenuDrop, int32, Index);
DECLARE_DYNAMIC_DELEGATE_OneParam(FPopUpMenuConsume, int32, Index);
DECLARE_DYNAMIC_DELEGATE_OneParam(FPopUpMenuOpen, int32, Index);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPopUpMenuDestructed, UUserWidget*, Menu);

UCLASS()
class NORMALINVENTORY_API UNI_ItemPopUp : public UUserWidget
{
	GENERATED_BODY()
public:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;

	UPROPERTY(BlueprintAssignable, Category = "Inventory|PopUp")
	FPopUpMenuDestructed OnPopUpDestructed;

	FPopUpMenuSplit OnSplit;
	FPopUpMenuDrop OnDrop;
	FPopUpMenuConsume OnConsume;
	FPopUpMenuOpen OnOpen;

	int32 GetSplitAmount() const;
	void CollapseSplitButton() const;
	void CollapseConsumeButton() const;
	void CollapseOpenButton() const;
	void ShowSplitButton() const;
	void ShowConsumeButton() const;
	void ShowOpenButton() const;
	void SetSliderParams(const float Max, const float Value) const;

	FVector2D GetBoxSize() const;
	int32 GetGridIndex() const { return GridIndex; };
	void SetGridIndex(const int32 Index) { GridIndex = Index; };
private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FNI_DeepReviewFixTestAccess;
#endif
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Split;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Drop;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Consume;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Open;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USlider> Slider_Split;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_SplitAmount;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> SizeBox_Root;

	int32 GridIndex{INDEX_NONE};
	bool bIsSliderCapturing = false;

	UFUNCTION()
	void SplitButtonClicked();
	UFUNCTION()
	void DropButtonClicked();
	UFUNCTION()
	void ConsumeButtonClicked();
	UFUNCTION()
	void OpenButtonClicked();
	UFUNCTION()
	void SliderValueChanged(float Value);
	UFUNCTION()
	void HandleSliderMouseCaptureBegin();
	UFUNCTION()
	void HandleSliderMouseCaptureEnd();
};
