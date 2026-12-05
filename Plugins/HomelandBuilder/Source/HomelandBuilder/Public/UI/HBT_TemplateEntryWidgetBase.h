// Copyright @Xilan

#pragma once

#include "Blueprint/IUserObjectListEntry.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateColor.h"
#include "HBT_TemplateEntryWidgetBase.generated.h"

class UButton;
class UHBT_TemplateEntryViewModel;
class UImage;
class UTextBlock;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FHBT_OnTemplateEntrySelectedBP,
	UHBT_TemplateEntryViewModel*, Entry);

/**
 * Template list ListView entry widget base class.
 * BP subclasses must provide same-name BindWidget members:
 *   - IconImage (UImage)
 *   - DisplayNameText (UTextBlock)
 *   - PriceText (UTextBlock)
 *   - DaysText (UTextBlock)
 *   - SelectButton (UButton)
 *
 * Project rule: required widget binding only.
 */
UCLASS(Abstract)
class HOMELANDBUILDER_API UHBT_TemplateEntryWidgetBase : public UUserWidget, public IUserObjectListEntry
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|UI")
	UHBT_TemplateEntryViewModel* GetEntryViewModel() const { return EntryViewModel; }

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void SetEntryViewModel(UHBT_TemplateEntryViewModel* InEntryViewModel);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void RefreshFromViewModel();

	UPROPERTY(BlueprintAssignable, Category="HomelandBuilder|Template|UI")
	FHBT_OnTemplateEntrySelectedBP OnEntrySelected;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	virtual void NativeOnListItemObjectSet(UObject* ListItemObject) override;
	virtual void NativeOnEntryReleased() override;

	UFUNCTION(BlueprintImplementableEvent, Category="HomelandBuilder|Template|UI",
		meta=(DisplayName="On Entry View Model Set"))
	void K2_OnEntryViewModelSet();

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UTextBlock> DisplayNameText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UTextBlock> PriceText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UTextBlock> DaysText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UButton> SelectButton;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	TObjectPtr<UHBT_TemplateEntryViewModel> EntryViewModel;

private:
	void BindToEntryViewModel(UHBT_TemplateEntryViewModel* InEntryViewModel);
	void UnbindFromEntryViewModel();
	void CacheDefaultVisualsIfNeeded();
	void SanitizePlaceholderTextBlocks();

	UFUNCTION()
	void HandleSelectButtonClicked();

	TWeakObjectPtr<UHBT_TemplateEntryViewModel> BoundEntryViewModel;
	FLinearColor DefaultSelectButtonColor = FLinearColor::White;
	FSlateColor DefaultDisplayNameColor = FSlateColor(FLinearColor::White);
	bool bHasCachedDefaultVisuals = false;
	bool bHasSanitizedPlaceholders = false;
};
