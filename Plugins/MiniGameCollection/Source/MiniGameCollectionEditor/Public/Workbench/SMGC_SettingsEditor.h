// Copyright @Cooker Dev

#pragma once

#include "Widgets/SCompoundWidget.h"

class UMGC_MinigameSettings;
class UMGC_MinigameSettingSection;
class FMGC_SettingsEditorToolkit;
class IDetailsView;
class SBox;
class SVerticalBox;

/**
 * 《小游戏设置合集》工作台主控件（NI Item Workbench 同款布局）：
 * 顶部资产横幅 + 左侧分区导航（每个 MiniGame 一段）+ 右侧分区详情。
 */
class MINIGAMECOLLECTIONEDITOR_API SMGC_SettingsEditor : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMGC_SettingsEditor) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UMGC_MinigameSettings>, Settings)
		SLATE_ARGUMENT(TWeakPtr<FMGC_SettingsEditorToolkit>, EditorToolkit)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SelectSectionForTests(int32 SectionIndex) { SelectSection(SectionIndex); }
	int32 GetSelectedSectionIndex() const { return SelectedSectionIndex; }
	int32 GetSectionCount() const;
	TSharedPtr<SWidget> GetActiveSectionContent() const;

private:
	// ---- 结构 ----
	TSharedRef<SWidget> BuildHeroBanner();
	TSharedRef<SWidget> BuildSectionNavItem(int32 SectionIndex);
	void RefreshSections(bool bRebuildContent = true);
	void SelectSection(int32 SectionIndex);
	void RebuildSectionContent();
	FReply OnNavItemClicked(int32 SectionIndex);
	FReply OnAddSectionClicked();
	FReply OnFillDefaultSectionsClicked();
	FReply OnRemoveSectionClicked();

	UMGC_MinigameSettingSection* GetSectionAt(int32 Index) const;
	FText GetSectionSummaryText(UMGC_MinigameSettingSection* Section) const;

	/** 资产（弱引用；Toolkit 持有强引用） */
	TWeakObjectPtr<UMGC_MinigameSettings> Settings;
	TWeakPtr<FMGC_SettingsEditorToolkit> EditorToolkit;

	TSharedPtr<SVerticalBox> NavigationBox;
	TSharedPtr<SBox> ContentBox;
	TSharedPtr<IDetailsView> SectionDetails;

	int32 SelectedSectionIndex = INDEX_NONE;
	bool bIsRefreshingNavigation = false;
	bool bIsBuildingSection = false;
};
