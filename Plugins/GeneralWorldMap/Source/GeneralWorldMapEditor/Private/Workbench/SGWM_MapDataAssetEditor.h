// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "EditorUndoClient.h"
#include "Localization/GWM_EditorLoc.h"

class UGWM_MapDataAsset;
class FGWM_MapDataAssetEditorToolkit;
class IDetailsView;
class SBox;
class SVerticalBox;
struct FPropertyAndParent;
struct FPropertyChangedEvent;

enum class EGWM_MapEditorSection : uint8
{
	GlobalBasics = 0,
	MapTiles,
	POILegend,
	POITracking,   // 【重点：POI 追踪与导航设定】
	CustomMarkers,
	Diagnostics,
	Count
};

/**
 * UGWM_MapDataAsset 专属统一工作台主控件（NI Item Workbench 同款体系）。
 * 包含顶部 HeroBanner (带语言切换器) + 左侧六大分区导航 + 右侧聚焦详情视图。
 */
class SGWM_MapDataAssetEditor : public SCompoundWidget, public FEditorUndoClient
{
public:
	SLATE_BEGIN_ARGS(SGWM_MapDataAssetEditor) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UGWM_MapDataAsset>, MapDataAsset)
		SLATE_ARGUMENT(TWeakPtr<FGWM_MapDataAssetEditorToolkit>, EditorToolkit)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SGWM_MapDataAssetEditor() override;

	void SelectSectionByIndex(int32 SectionIndex);
	static constexpr int32 GetSectionCount() { return static_cast<int32>(EGWM_MapEditorSection::Count); }

	// ~FEditorUndoClient interface
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;
	// ~End FEditorUndoClient interface

private:
	// ---- DetailsView 回调 ----
	bool IsPropertyVisibleForCurrentSection(const FPropertyAndParent& PropertyAndParent) const;
	void HandleFinishedChangingProperties(const FPropertyChangedEvent& Event);

	// ---- UI 结构构建 ----
	TSharedRef<SWidget> BuildHeroBanner();
	TSharedRef<SWidget> BuildSidebarNavigation();
	TSharedRef<SWidget> BuildSectionNavItem(EGWM_MapEditorSection Section, const FText& Title, const FName& IconName);
	TSharedRef<SWidget> BuildLanguageSwitcherWidget();
	TSharedRef<SWidget> MakeLanguageMenuWidget();

	void SelectSection(EGWM_MapEditorSection NewSection);
	void RebuildSectionContent();
	void HandleLanguageChanged();

	// ---- 快捷动作逻辑 ----
	FReply OnValidateAssetClicked();
	FReply OnCaptureBoundsFromLevelClicked();
	FReply OnSaveAssetClicked();
	FReply OnQuickAddStandardTileClicked();
	FReply OnAutoGenerateGridTilesClicked();
	FReply OnQuickAddCommonPOITagClicked();
	FReply OnAddQuestTrackingPresetClicked();
	FReply OnBakeStaticPOIsFromLevelClicked();
	FReply OnSimulateTrackingTestClicked();

	// ---- 状态与文案提取 ----
	FText GetAutoGenerateGridButtonText() const;
	FText GetSectionSummaryText(EGWM_MapEditorSection Section) const;
	FText GetValidationStatusText() const;
	FSlateColor GetValidationStatusColor() const;

	TWeakObjectPtr<UGWM_MapDataAsset> MapDataAsset;
	TWeakPtr<FGWM_MapDataAssetEditorToolkit> EditorToolkit;

	TSharedPtr<SVerticalBox> NavigationBox;
	TSharedPtr<SBox> ContentBox;
	TSharedPtr<IDetailsView> DetailsView;

	EGWM_MapEditorSection CurrentSection = EGWM_MapEditorSection::GlobalBasics;
	TArray<FString> CachedValidationErrors;
	FDelegateHandle LanguageChangedHandle;
	FDelegateHandle FinishedChangingPropertiesHandle;

	// 追踪模拟测试状态
	FString SimulatedTestStatus;
	bool bIsBuildingSection = false;
};
