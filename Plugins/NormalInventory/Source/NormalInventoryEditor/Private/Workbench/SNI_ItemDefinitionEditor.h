// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Workbench/NI_ItemEditorSectionProvider.h"
#include "Widgets/SCompoundWidget.h"

class FNI_ItemDefinitionEditorToolkit;
class SBox;
class SVerticalBox;
struct FPropertyChangedEvent;

class SNI_ItemDefinitionEditor final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNI_ItemDefinitionEditor)
		: _IsReadOnly(false)
	{}
		SLATE_ARGUMENT(TWeakObjectPtr<UNI_ItemDefinition>, ItemDefinition)
		SLATE_ARGUMENT(TWeakPtr<FNI_ItemDefinitionEditorToolkit>, EditorToolkit)
		SLATE_ARGUMENT(bool, IsReadOnly)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments);
	virtual ~SNI_ItemDefinitionEditor() override;

	FName GetSelectedSectionId() const { return SelectedSectionId; }
	TArray<FName> GetAvailableSectionIds() const;
	void ActivateSection(FName SectionId);
	TSharedPtr<SWidget> GetActiveSectionContent() const;
	void TriggerSectionContextRefresh();
	void RefreshForReloadedAsset(UNI_ItemDefinition* ReloadedAsset);

private:
	void RefreshSections();
	void RefreshNavigationItems(bool bRebuildContent = false);
	void HandlePostUndoRedo();
	void HandleLanguageChanged();
	void HandleBlueprintOrAssetChanged();
	void HandleAssetsDeleted(const TArray<UClass*>& DeletedAssetClasses);
	void HandleObjectPropertyChanged(UObject* ChangedObject, FPropertyChangedEvent& PropertyChangedEvent);
	void UpdateCachedBannerData();
	void UpdateCachedSelectedStatus();
	void ShowSelectedSection();
	FReply SelectSection(FName SectionId);
	FReply OnAddCustomDataAssetClicked();
	FNI_ItemEditorSectionContext MakeContext();
	FNI_ItemEditorSectionStatus GetSelectedSectionStatus() const;
	FText GetStateLabel(ENI_ItemEditorSectionState State) const;

	// Event-driven Slate attribute getters (no per-frame reflection or recalculation)
	UTexture2D* GetCachedHeroIcon() const { return CachedIcon.Get(); }
	FText GetCachedHeroBadgeText() const { return CachedHeroBadgeText; }
	FText GetCachedHeroItemName() const { return CachedHeroItemName; }
	FText GetCachedHeroTagText() const { return CachedHeroTagText; }
	FSlateColor GetCachedHeroTagBgColor() const;
	FSlateColor GetCachedHeroTagTextColor() const;
	FText GetCachedHeroPackagePath() const { return CachedHeroPackagePath; }
	FText GetCachedReadOnlyText() const { return CachedReadOnlyText; }
	FText GetCachedAddCustomDAText() const { return CachedAddCustomDAText; }
	FText GetCachedAddCustomDATooltip() const { return CachedAddCustomDATooltip; }
	FText GetCachedLanguageLabel() const { return CachedLanguageLabel; }
	FText GetCachedLanguageTooltip() const { return CachedLanguageTooltip; }
	bool CanAddCustomDataAsset() const { return !bIsReadOnly && ItemDefinition.IsValid(); }
	FSlateColor GetCachedStatusBgColor() const;
	FSlateColor GetCachedStatusTextColor() const;
	FText GetCachedStatusIconText() const;
	FText GetCachedStatusSummaryText() const { return CachedSelectedStatus.Summary; }

	TSharedRef<SWidget> BuildHeroBanner();
	TSharedRef<SWidget> BuildSectionNavItem(const TSharedRef<INI_ItemEditorSectionProvider>& Provider, const FNI_ItemEditorSectionContext& Context);
	TSharedRef<SWidget> BuildGroupHeader(const FText& GroupTitle, const FName& IconName);
	TSharedRef<SWidget> BuildLanguageSwitcherWidget();
	TSharedRef<SWidget> MakeLanguageMenuWidget();

	TWeakObjectPtr<UNI_ItemDefinition> ItemDefinition;
	TWeakPtr<FNI_ItemDefinitionEditorToolkit> EditorToolkit;
	TArray<TSharedRef<INI_ItemEditorSectionProvider>> Providers;
	FName SelectedSectionId;
	TSharedPtr<SVerticalBox> NavigationBox;
	TSharedPtr<SBox> ContentBox;
	FDelegateHandle SectionsChangedHandle;
	FDelegateHandle PostUndoRedoHandle;
	FDelegateHandle LanguageChangedHandle;
	FDelegateHandle BlueprintCompiledHandle;
	FDelegateHandle BlueprintReinstancedHandle;
	FDelegateHandle AssetsDeletedHandle;
	FDelegateHandle ObjectPropertyChangedHandle;

	// Event-driven cached Hero Banner & Selected Section status
	TWeakObjectPtr<UTexture2D> CachedIcon;
	FSoftObjectPath LastAttemptedIconPath;
	FText CachedHeroBadgeText;
	FText CachedHeroItemName;
	FText CachedHeroTagText;
	FText CachedHeroPackagePath;
	FText CachedReadOnlyText;
	FText CachedAddCustomDAText;
	FText CachedAddCustomDATooltip;
	FText CachedLanguageLabel;
	FText CachedLanguageTooltip;
	bool bCachedHeroHasValidTag = false;
	FNI_ItemEditorSectionStatus CachedSelectedStatus;

	bool bIsReadOnly = false;
	bool bIsRefreshingNavigation = false;
	bool bIsBuildingSection = false;
};
