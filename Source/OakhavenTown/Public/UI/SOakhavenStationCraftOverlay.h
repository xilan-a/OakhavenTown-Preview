// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AActor;
class APlayerController;
class SScrollBox;
class STextBlock;
class SVerticalBox;
class SWidget;
class UNI_InventoryBaseComponent;
struct FEGA_StationRecipeSpec;

DECLARE_DELEGATE(FOakhavenOnStationCraftOverlayClosed);
DECLARE_DELEGATE_TwoParams(FOakhavenOnStationCraftRequested, AActor* /*StationActor*/, FName /*RecipeId*/);

/**
 * Pure C++ Slate Modal Overlay for Actor-Parity Parameterized Stations (EGA v5 Seam 3).
 *
 * Opened when the Player presses `F` on a parameterized crafting/cooking station (e.g. `Stove_HearthTavern_01`).
 * Displays station ownership, live `FEGA_StandingAuthorization` permission status, declarative `FEGA_StationRecipeSpec`
 * inputs vs live `UNI_InventoryBaseComponent` counts, and executes recipes via the exact same server-authoritative
 * `IEGA_ParameterizedStationPort::ExecuteStationRecipeAuthoritative` path used by NPCs.
 *
 * Strictly pure Slate (no UMG optional widget bindings); Escape or Close button cleanly restores gameplay input.
 */
class OAKHAVENTOWN_API SOakhavenStationCraftOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SOakhavenStationCraftOverlay)
	{}
		SLATE_ARGUMENT(TWeakObjectPtr<APlayerController>, OwningPlayerController)
		SLATE_ARGUMENT(TWeakObjectPtr<AActor>, StationActor)
		SLATE_ARGUMENT(TWeakObjectPtr<UNI_InventoryBaseComponent>, PlayerInventory)
		SLATE_ARGUMENT(FName, LocalPlayerEntityId)
		SLATE_ARGUMENT(FText, LocalPlayerDisplayName)
		SLATE_EVENT(FOakhavenOnStationCraftOverlayClosed, OnRequestClose)
		SLATE_EVENT(FOakhavenOnStationCraftRequested, OnExecuteRecipe)
	SLATE_END_ARGS()

	virtual ~SOakhavenStationCraftOverlay() override;

	void Construct(const FArguments& InArgs);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	/** Re-queries `IEGA_ParameterizedStationPort` & player NI inventory and rebuilds recipe cards. */
	void RefreshStationView();

	/** Updates the top status/feedback banner after server authoritative recipe execution completes. */
	void ShowServerResultFeedback(bool bSucceeded, const FString& Message);

	int32 GetDisplayedRecipeCount() const { return CachedRecipeCount; }
	const FString& GetLastFeedbackText() const { return LastFeedbackText; }

private:
	TSharedRef<SWidget> BuildRecipeCard(const FEGA_StationRecipeSpec& Recipe, bool bCanExecuteNow, const FString& BlockedReason);
	FReply HandleExecuteRecipeClicked(FName RecipeId);
	FReply HandleCloseClicked();

	void BindInventoryDelegate();
	void UnbindInventoryDelegate();

	TWeakObjectPtr<APlayerController> OwningPlayerController;
	TWeakObjectPtr<AActor> StationActor;
	TWeakObjectPtr<UNI_InventoryBaseComponent> PlayerInventory;
	FName LocalPlayerEntityId = NAME_None;
	FText LocalPlayerDisplayName;

	FOakhavenOnStationCraftOverlayClosed OnRequestClose;
	FOakhavenOnStationCraftRequested OnExecuteRecipe;

	TSharedPtr<STextBlock> StationTitleText;
	TSharedPtr<STextBlock> StationOwnerAndAuthText;
	TSharedPtr<STextBlock> FeedbackBannerText;
	TSharedPtr<SVerticalBox> RecipeListBox;

	int32 CachedRecipeCount = 0;
	FString LastFeedbackText;
	bool bFeedbackWasSuccess = true;
};
