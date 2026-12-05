// Copyright @Xilan

#include "Workbench/SGWM_MapDataAssetEditor.h"
#include "Actors/GWM_MapBakeBounds.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Data/GWM_MapDataAsset.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IDetailsView.h"
#include "Misc/MessageDialog.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Solvers/GWM_TrackingMath.h"
#include "Types/GWM_Tags.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/GWM_MapDataAssetEditorToolkit.h"

#define LOCTEXT_NAMESPACE "SGWM_MapDataAssetEditor"

namespace GWM_MapWorkbenchInternal
{
	static void ShowToast(const FText& Message, float ExpireDuration = 3.0f)
	{
		FNotificationInfo Info(Message);
		Info.ExpireDuration = ExpireDuration;
		FSlateNotificationManager::Get().AddNotification(Info);
	}

	static AGWM_MapBakeBounds* FindLevelBakeBoundsActor()
	{
		if (!GEditor) return nullptr;
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!World) return nullptr;

		for (TActorIterator<AGWM_MapBakeBounds> It(World); It; ++It)
		{
			if (IsValid(*It)) return *It;
		}
		return nullptr;
	}
}

void SGWM_MapDataAssetEditor::Construct(const FArguments& InArgs)
{
	MapDataAsset = InArgs._MapDataAsset;
	EditorToolkit = InArgs._EditorToolkit;

	// 创建属性编辑器 View
	FDetailsViewArgs DetailsArgs;
	DetailsArgs.bUpdatesFromSelection = false;
	DetailsArgs.bLockable = false;
	DetailsArgs.bShowPropertyMatrixButton = false;
	DetailsArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsArgs.ViewIdentifier = "GWM_MapDataAssetDetails";

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
	DetailsView = PropertyEditorModule.CreateDetailView(DetailsArgs);

	// 分区属性过滤：按顶层 RootProp 白名单映射，保证所有结构体/容器子字段正确继承可见性
	DetailsView->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateSP(this, &SGWM_MapDataAssetEditor::IsPropertyVisibleForCurrentSection));
	FinishedChangingPropertiesHandle = DetailsView->OnFinishedChangingProperties().AddSP(this, &SGWM_MapDataAssetEditor::HandleFinishedChangingProperties);

	if (UGWM_MapDataAsset* Asset = MapDataAsset.Get())
	{
		DetailsView->SetObject(Asset);
		Asset->ValidateDataAsset(CachedValidationErrors);
	}

	// 监听工作台本地化语言变更
	LanguageChangedHandle = FGWM_EditorLoc::OnLanguageChanged.AddSP(this, &SGWM_MapDataAssetEditor::HandleLanguageChanged);

	if (GEditor) GEditor->RegisterForUndo(this);

	ChildSlot
	[
		SNew(SVerticalBox)
		// 1. 顶部 HeroBanner
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			BuildHeroBanner()
		]
		// 2. 主体工作区分栏 (左侧导航 + 右侧详情)
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSplitter)
			.Orientation(Orient_Horizontal)
			+ SSplitter::Slot()
			.Value(0.28f)
			[
				BuildSidebarNavigation()
			]
			+ SSplitter::Slot()
			.Value(0.72f)
			[
				SAssignNew(ContentBox, SBox)
				.Padding(FMargin(16.0f))
			]
		]
	];

	SelectSection(EGWM_MapEditorSection::GlobalBasics);
}

SGWM_MapDataAssetEditor::~SGWM_MapDataAssetEditor()
{
	if (GEditor) GEditor->UnregisterForUndo(this);
	if (LanguageChangedHandle.IsValid()) FGWM_EditorLoc::OnLanguageChanged.Remove(LanguageChangedHandle);

	if (DetailsView.IsValid())
	{
		if (FinishedChangingPropertiesHandle.IsValid())
		{
			DetailsView->OnFinishedChangingProperties().Remove(FinishedChangingPropertiesHandle);
		}
		DetailsView->SetIsPropertyVisibleDelegate(FIsPropertyVisible());
		DetailsView->SetObject(nullptr);
	}
}

bool SGWM_MapDataAssetEditor::IsPropertyVisibleForCurrentSection(const FPropertyAndParent& PropertyAndParent) const
{
	// ParentProperties[0] 是直接父属性，Last() 为 UGWM_MapDataAsset 顶层根属性
	const FProperty* RootProp = PropertyAndParent.ParentProperties.Num() > 0
		? PropertyAndParent.ParentProperties.Last()
		: &PropertyAndParent.Property;
	if (!RootProp) return false;

	const FName RootName = RootProp->GetFName();
	switch (CurrentSection)
	{
	case EGWM_MapEditorSection::GlobalBasics:
		return RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, MapId)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, SchemaVersion)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, GlobalMapBounds)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, RegionDisplayNames);
	case EGWM_MapEditorSection::MapTiles:
		return RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, MapTiles)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, PlaceholderTileTexture);
	case EGWM_MapEditorSection::POILegend:
		return RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, POIIconConfigs)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, DefaultIconConfig)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, BakedStaticPOIs)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, PlayerArrowBrush)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, ClusterPOIBrush)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, DefaultPOIBrush)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, QuestPOIBrush);
	case EGWM_MapEditorSection::POITracking:
		return RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, TrackingArrivalDistance)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, IndicatorScreenEdgePadding)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, FastTravelSafetyOffset)
			|| RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, bAllowFastTravelToUndiscovered);
	case EGWM_MapEditorSection::CustomMarkers:
		return RootName == GET_MEMBER_NAME_CHECKED(UGWM_MapDataAsset, CustomMarkerOptions);
	default:
		return true;
	}
}

void SGWM_MapDataAssetEditor::HandleFinishedChangingProperties(const FPropertyChangedEvent& Event)
{
	(void)Event;
	if (UGWM_MapDataAsset* Asset = MapDataAsset.Get())
	{
		Asset->UpdateBakedPOIsNormalized2D();
		Asset->ValidateDataAsset(CachedValidationErrors);
	}
}

void SGWM_MapDataAssetEditor::PostUndo(bool bSuccess)
{
	(void)bSuccess;
	if (UGWM_MapDataAsset* Asset = MapDataAsset.Get())
	{
		Asset->ValidateDataAsset(CachedValidationErrors);
	}
	if (DetailsView.IsValid()) DetailsView->ForceRefresh();
	if (CurrentSection == EGWM_MapEditorSection::Diagnostics) RebuildSectionContent();
}

void SGWM_MapDataAssetEditor::PostRedo(bool bSuccess)
{
	(void)bSuccess;
	if (UGWM_MapDataAsset* Asset = MapDataAsset.Get())
	{
		Asset->ValidateDataAsset(CachedValidationErrors);
	}
	if (DetailsView.IsValid()) DetailsView->ForceRefresh();
	if (CurrentSection == EGWM_MapEditorSection::Diagnostics) RebuildSectionContent();
}

TSharedRef<SWidget> SGWM_MapDataAssetEditor::BuildHeroBanner()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
		.Padding(FMargin(16.0f, 12.0f))
		[
			SNew(SHorizontalBox)
			// 左侧：资产图标与主副标题
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 16.0f, 0.0f)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("Icons.Package"))
				.DesiredSizeOverride(FVector2D(44.0f, 44.0f))
				.ColorAndOpacity(FLinearColor(0.25f, 0.65f, 0.95f, 1.0f))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						return MapDataAsset.IsValid() ? FText::FromName(MapDataAsset->GetFName()) : GWM_ED_LOC("InvalidAsset", "None", "无有效资产");
					})
					.Font(FAppStyle::GetFontStyle("HeadingMedium"))
					.ColorAndOpacity(FLinearColor::White)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f, 0.0f, 0.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							if (!MapDataAsset.IsValid()) return FText::GetEmpty();
							return FText::Format(GWM_ED_LOC("MapIdDesc", "MapId: {0} | Version: {1}", "地图语义标识: {0} | 版本: {1}"),
								FText::FromName(MapDataAsset->MapId.GetTagName()),
								FText::AsNumber(MapDataAsset->SchemaVersion));
						})
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
				]
			]
			// 中间：统计信息胶囊
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(16.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(FMargin(8.0f, 4.0f))
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							const int32 Count = MapDataAsset.IsValid() ? MapDataAsset->MapTiles.Num() : 0;
							return FText::Format(GWM_ED_LOC("TileCountStat", "Tiles: {0}", "切片数: {0}"), FText::AsNumber(Count));
						})
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(FMargin(8.0f, 4.0f))
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							const int32 Count = MapDataAsset.IsValid() ? MapDataAsset->POIIconConfigs.Num() : 0;
							return FText::Format(GWM_ED_LOC("IconCountStat", "Legends: {0}", "图例图标: {0}"), FText::AsNumber(Count));
						})
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(FMargin(8.0f, 4.0f))
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							const float Radius = MapDataAsset.IsValid() ? MapDataAsset->TrackingArrivalDistance : 500.0f;
							return FText::Format(GWM_ED_LOC("TrackingStat", "Arrival: {0}cm", "追踪到达: {0}cm"), FText::AsNumber(FMath::RoundToInt(Radius)));
						})
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(FMargin(8.0f, 4.0f))
					[
						SNew(STextBlock)
						.Text(this, &SGWM_MapDataAssetEditor::GetValidationStatusText)
						.ColorAndOpacity(this, &SGWM_MapDataAssetEditor::GetValidationStatusColor)
					]
				]
			]
			// 右侧：语言切换器与一键式动作按钮
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				// 语言切换下拉框
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					BuildLanguageSwitcherWidget()
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.ContentPadding(FMargin(10.0f, 5.0f))
					.OnClicked(this, &SGWM_MapDataAssetEditor::OnValidateAssetClicked)
					.Text_Lambda([]() { return GWM_ED_LOC("Btn_Validate", "Validate Health", "一键体检"); })
					.ToolTipText_Lambda([]() { return GWM_ED_LOC("Btn_Validate_Tip", "Run full health checks on tiles, bounds, and tracking parameters", "快速自检当前地图切片、边界与追踪设置是否完整合法"); })
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SButton)
					.ContentPadding(FMargin(8.0f, 5.0f))
					.OnClicked(this, &SGWM_MapDataAssetEditor::OnCaptureBoundsFromLevelClicked)
					.Text_Lambda([]() { return GWM_ED_LOC("Btn_CaptureBounds", "Capture Level Bounds", "从场景吸取 Bounds"); })
					.ToolTipText_Lambda([]() { return GWM_ED_LOC("Btn_CaptureBounds_Tip", "Find AGWM_MapBakeBounds in active level and auto-align GlobalMapBounds", "在当前关卡中查找 AGWM_MapBakeBounds 并自动对齐 GlobalMapBounds"); })
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SButton)
					.ContentPadding(FMargin(8.0f, 5.0f))
					.OnClicked(this, &SGWM_MapDataAssetEditor::OnSaveAssetClicked)
					.Text_Lambda([]() { return GWM_ED_LOC("Btn_Save", "Save Asset", "保存资产"); })
				]
			]
		];
}

TSharedRef<SWidget> SGWM_MapDataAssetEditor::BuildLanguageSwitcherWidget()
{
	return SNew(SComboButton)
		.ContentPadding(FMargin(8.0f, 4.0f))
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.OnGetMenuContent(this, &SGWM_MapDataAssetEditor::MakeLanguageMenuWidget)
		.ButtonContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("Icons.Localization"))
				.DesiredSizeOverride(FVector2D(16.0f, 16.0f))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([]()
				{
					switch (FGWM_EditorLoc::GetCurrentLanguage())
					{
					case EGWM_EditorLanguage::Chinese: return FText::FromString(TEXT("简体中文"));
					case EGWM_EditorLanguage::English: return FText::FromString(TEXT("English"));
					default: return GWM_ED_LOC("Lang_Auto", "Auto", "自动");
					}
				})
			]
		];
}

TSharedRef<SWidget> SGWM_MapDataAssetEditor::MakeLanguageMenuWidget()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.AddMenuEntry(
		GWM_ED_LOC("LangOpt_Follow", "Follow Editor", "跟随编辑器 (Follow Editor)"),
		GWM_ED_LOC("LangOpt_FollowTip", "Automatically match the current Unreal Editor language.", "根据 Unreal Editor 当前语言自动匹配。"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FGWM_EditorLoc::SetLanguage(EGWM_EditorLanguage::FollowEditor); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FGWM_EditorLoc::GetCurrentLanguage() == EGWM_EditorLanguage::FollowEditor; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	MenuBuilder.AddMenuEntry(
		FText::FromString(TEXT("English")),
		GWM_ED_LOC("LangOpt_EnTip", "Switch workbench language to English.", "将工作台语言切换为英文。"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FGWM_EditorLoc::SetLanguage(EGWM_EditorLanguage::English); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FGWM_EditorLoc::GetCurrentLanguage() == EGWM_EditorLanguage::English; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	MenuBuilder.AddMenuEntry(
		FText::FromString(TEXT("简体中文")),
		GWM_ED_LOC("LangOpt_ZhTip", "Switch workbench language to Simplified Chinese.", "将工作台语言切换为简体中文。"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FGWM_EditorLoc::SetLanguage(EGWM_EditorLanguage::Chinese); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FGWM_EditorLoc::GetCurrentLanguage() == EGWM_EditorLanguage::Chinese; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	return MenuBuilder.MakeWidget();
}

TSharedRef<SWidget> SGWM_MapDataAssetEditor::BuildSidebarNavigation()
{
	SAssignNew(NavigationBox, SVerticalBox);

	// 重新装填六大分区导航
	HandleLanguageChanged();

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(FMargin(6.0f, 10.0f))
		[
			NavigationBox.ToSharedRef()
		];
}

void SGWM_MapDataAssetEditor::HandleLanguageChanged()
{
	if (NavigationBox.IsValid())
	{
		NavigationBox->ClearChildren();

		NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			BuildSectionNavItem(EGWM_MapEditorSection::GlobalBasics, GWM_ED_LOC("Sec_Basics", "Global Bounds & Basics", "全局边界与基础设定"), "Icons.World")
		];
		NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			BuildSectionNavItem(EGWM_MapEditorSection::MapTiles, GWM_ED_LOC("Sec_Tiles", "Map Tiles & Streaming", "地图切片与流式贴图"), "Icons.Layout")
		];
		NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			BuildSectionNavItem(EGWM_MapEditorSection::POILegend, GWM_ED_LOC("Sec_Legend", "POI Legend, Brushes & Baked POIs", "POI 图例、画刷与静态烘焙"), "Icons.Pinned")
		];
		NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			BuildSectionNavItem(EGWM_MapEditorSection::POITracking, GWM_ED_LOC("Sec_Tracking", "POI Tracking & Navigation", "POI 追踪与导航设定"), "Icons.Transform")
		];
		NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			BuildSectionNavItem(EGWM_MapEditorSection::CustomMarkers, GWM_ED_LOC("Sec_Markers", "Custom Marker Options", "玩家自定义标记配置"), "Icons.Tag")
		];
		NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			BuildSectionNavItem(EGWM_MapEditorSection::Diagnostics, GWM_ED_LOC("Sec_Diag", "Health Diagnostics", "资产体检与健康诊断"), "Icons.Validate")
		];
	}

	RebuildSectionContent();
}

TSharedRef<SWidget> SGWM_MapDataAssetEditor::BuildSectionNavItem(
	EGWM_MapEditorSection Section,
	const FText& Title,
	const FName& IconName)
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "FlatButton")
		.ContentPadding(FMargin(8.0f, 6.0f))
		.OnClicked_Lambda([this, Section]()
		{
			SelectSection(Section);
			return FReply::Handled();
		})
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(IconName))
					.DesiredSizeOverride(FVector2D(16.0f, 16.0f))
					.ColorAndOpacity_Lambda([this, Section]()
					{
						return CurrentSection == Section ? FLinearColor(0.2f, 0.7f, 1.0f) : FLinearColor(0.75f, 0.75f, 0.75f);
					})
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Title)
					.Font(FAppStyle::GetFontStyle("NormalFontBold"))
					.ColorAndOpacity_Lambda([this, Section]()
					{
						return CurrentSection == Section ? FLinearColor(0.2f, 0.7f, 1.0f) : FLinearColor::White;
					})
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(22.0f, 2.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this, Section]()
				{
					return GetSectionSummaryText(Section);
				})
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		];
}

void SGWM_MapDataAssetEditor::SelectSectionByIndex(int32 SectionIndex)
{
	const int32 Clamped = FMath::Clamp(SectionIndex, 0, GetSectionCount() - 1);
	SelectSection(static_cast<EGWM_MapEditorSection>(Clamped));
}

void SGWM_MapDataAssetEditor::SelectSection(EGWM_MapEditorSection NewSection)
{
	CurrentSection = NewSection;
	if (DetailsView.IsValid()) DetailsView->ForceRefresh();
	RebuildSectionContent();
}

void SGWM_MapDataAssetEditor::RebuildSectionContent()
{
	if (bIsBuildingSection || !ContentBox.IsValid()) return;
	TGuardValue<bool> BuildingGuard(bIsBuildingSection, true);

	UGWM_MapDataAsset* Asset = MapDataAsset.Get();
	if (!Asset)
	{
		ContentBox->SetContent(
			SNew(STextBlock).Text(GWM_ED_LOC("NoAssetContent", "Current asset is invalid.", "当前资产无效。")));
		return;
	}

	if (CurrentSection == EGWM_MapEditorSection::Diagnostics)
	{
		Asset->ValidateDataAsset(CachedValidationErrors);

		TSharedPtr<SVerticalBox> ErrorListBox = SNew(SVerticalBox);
		if (CachedValidationErrors.Num() == 0)
		{
			ErrorListBox->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 16.0f)
				.HAlign(HAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush("Icons.SuccessWithColor"))
						.DesiredSizeOverride(FVector2D(18.0f, 18.0f))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(GWM_ED_LOC("AllValidMsg", "All map data checks passed! Zero errors detected.", "恭喜！当前地图数据资产通过全部完整性检验，无任何潜在报错。"))
						.Font(FAppStyle::GetFontStyle("HeadingSmall"))
						.ColorAndOpacity(FLinearColor(0.2f, 0.85f, 0.3f))
					]
				];
		}
		else
		{
			for (const FString& Err : CachedValidationErrors)
			{
				ErrorListBox->AddSlot()
					.AutoHeight()
					.Padding(0.0f, 4.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
						.Padding(FMargin(12.0f, 8.0f))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(0.0f, 0.0f, 8.0f, 0.0f)
							[
								SNew(SImage)
								.Image(FAppStyle::GetBrush("Icons.WarningWithColor"))
								.DesiredSizeOverride(FVector2D(16.0f, 16.0f))
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(FText::FromString(Err))
								.ColorAndOpacity(FLinearColor(1.0f, 0.4f, 0.3f))
							]
						]
					];
			}
		}

		ContentBox->SetContent(
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 12.0f)
				[
					SNew(STextBlock)
					.Text(GWM_ED_LOC("DiagHeading", "Map Data Asset Health Diagnostics", "地图数据资产健康体检报告"))
					.Font(FAppStyle::GetFontStyle("HeadingSmall"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					ErrorListBox.ToSharedRef()
				]
			]
		);
		return;
	}

	// 针对其它分区的专属操作卡片与属性视图
	TSharedPtr<SVerticalBox> SectionBox = SNew(SVerticalBox);

	if (CurrentSection == EGWM_MapEditorSection::GlobalBasics)
	{
		SectionBox->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
				.Padding(FMargin(12.0f, 8.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(GWM_ED_LOC("BasicsHelp", "Tip: Configure GlobalMapBounds projection reference and localized RegionDisplayNames here.", "提示：在此配置全局地图边界 (GlobalMapBounds) 投影基准以及区域本地化名称映射 (RegionDisplayNames)。"))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SButton)
						.Text(GWM_ED_LOC("QuickCaptureBtn", "Capture From Level", "从当前关卡吸取"))
						.OnClicked(this, &SGWM_MapDataAssetEditor::OnCaptureBoundsFromLevelClicked)
					]
				]
			];
	}
	else if (CurrentSection == EGWM_MapEditorSection::MapTiles)
	{
		SectionBox->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
				.Padding(FMargin(12.0f, 8.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(GWM_ED_LOC("TilesHelp", "Tip: Tiles are loaded asynchronously via soft object references for massive streaming worlds.", "提示：切片贴图采用软引用异步流式加载，支持大世界超清分块展示。"))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SButton)
						.Text(GWM_ED_LOC("AddTileBtn", "+ Add Standard Tile (Align Bounds)", "+ 添加标准切片 (对齐全局Bounds)"))
						.OnClicked(this, &SGWM_MapDataAssetEditor::OnQuickAddStandardTileClicked)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(6.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SButton)
						.Text(this, &SGWM_MapDataAssetEditor::GetAutoGenerateGridButtonText)
						.ToolTipText(GWM_ED_LOC("AutoGenerateTilesBtnTip", "Auto partition Bounds into grid tiles (reads TileGridX/Y from level bake bounds if present).", "将全局包围盒自动细分为 NxM 块切片配置（优先读取关卡中 AGWM_MapBakeBounds 的分块设定）"))
						.OnClicked(this, &SGWM_MapDataAssetEditor::OnAutoGenerateGridTilesClicked)
					]
				]
			];
	}
	else if (CurrentSection == EGWM_MapEditorSection::POILegend)
	{
		SectionBox->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
				.Padding(FMargin(12.0f, 8.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(GWM_ED_LOC("LegendHelp", "Tip: Configure POI legend entries, global fallback brushes, and baked static POIs.", "提示：在此配置 POI 图例、全局回退画刷 (Brushes) 及离线烘焙静态 POI 列表。"))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SButton)
						.Text(GWM_ED_LOC("AddCommonPOIBtn", "+ Add Merchant/Town Tags", "+ 快速补齐常用商人和城镇标签"))
						.OnClicked(this, &SGWM_MapDataAssetEditor::OnQuickAddCommonPOITagClicked)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(8.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
						.Text(GWM_ED_LOC("BakePOIBtn", "Scan & Bake Level POIs", "扫描并烘焙关卡静态 POI"))
						.ToolTipText(GWM_ED_LOC("BakePOIBtnTip", "Scan static POIs in active editor world (in World Partition levels, only loaded cells are scanned and unloaded entries are preserved).", "扫描当前编辑关卡中的静态 POI（在 World Partition 关卡中仅扫描已加载单元并保留未加载区的历史烘焙条目）。"))
						.OnClicked(this, &SGWM_MapDataAssetEditor::OnBakeStaticPOIsFromLevelClicked)
					]
				]
			];
	}
	else if (CurrentSection == EGWM_MapEditorSection::POITracking)
	{
		// 专属 POI 追踪与导航卡片
		SectionBox->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
				.Padding(FMargin(14.0f, 10.0f))
				[
					SNew(SVerticalBox)
					// 标题与规则概述
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(GWM_ED_LOC("TrackingHeader", "POI Navigation & Tracking Policy", "POI 导航与追踪运行时设定"))
						.Font(FAppStyle::GetFontStyle("NormalFontBold"))
						.ColorAndOpacity(FLinearColor(0.2f, 0.75f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 4.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							const UGWM_MapDataAsset* CurrentAsset = MapDataAsset.Get();
							if (!CurrentAsset) return FText::GetEmpty();
							return FText::Format(
								GWM_ED_LOC("TrackingDesc",
									"Arrival Distance: {0} cm | HUD Edge Padding: (L:{1}, T:{2}, R:{3}, B:{4}) px | Fast Travel Safe Offset: ({5}, {6}, {7})",
									"到达判定距离: {0} cm | 屏幕边缘边距: (左:{1}, 上:{2}, 右:{3}, 下:{4}) 像素 | 快速传送安全离地偏移: ({5}, {6}, {7})"),
								FText::AsNumber(FMath::RoundToInt(CurrentAsset->TrackingArrivalDistance)),
								FText::AsNumber(FMath::RoundToInt(CurrentAsset->IndicatorScreenEdgePadding.Left)),
								FText::AsNumber(FMath::RoundToInt(CurrentAsset->IndicatorScreenEdgePadding.Top)),
								FText::AsNumber(FMath::RoundToInt(CurrentAsset->IndicatorScreenEdgePadding.Right)),
								FText::AsNumber(FMath::RoundToInt(CurrentAsset->IndicatorScreenEdgePadding.Bottom)),
								FText::AsNumber(FMath::RoundToInt(CurrentAsset->FastTravelSafetyOffset.X)),
								FText::AsNumber(FMath::RoundToInt(CurrentAsset->FastTravelSafetyOffset.Y)),
								FText::AsNumber(FMath::RoundToInt(CurrentAsset->FastTravelSafetyOffset.Z))
							);
						})
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
					// 交互式模拟测试与动作
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 10.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(0.0f, 0.0f, 8.0f, 0.0f)
						[
							SNew(SButton)
							.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
							.ContentPadding(FMargin(10.0f, 5.0f))
							.OnClicked(this, &SGWM_MapDataAssetEditor::OnSimulateTrackingTestClicked)
							.Text(GWM_ED_LOC("Btn_SimulateTest", "Run Tracking Simulator", "运行模拟追踪计算"))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SButton)
							.ContentPadding(FMargin(8.0f, 5.0f))
							.OnClicked(this, &SGWM_MapDataAssetEditor::OnAddQuestTrackingPresetClicked)
							.Text(GWM_ED_LOC("Btn_AddQuestPreset", "+ Add Quest Tracking Preset", "+ 预设任务追踪高亮图例"))
						]
					]
					// 模拟测试结果输出条目
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 8.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							if (SimulatedTestStatus.IsEmpty()) return GWM_ED_LOC("SimIdle", "Click 'Run Tracking Simulator' to test screen-edge Ray-Box clipping and distance calculation.", "点击 '运行模拟追踪计算' 测试视口 Ray-Box 裁剪与距离计算。");
							return FText::FromString(SimulatedTestStatus);
						})
						.ColorAndOpacity(FLinearColor(0.3f, 0.9f, 0.5f))
					]
				]
			];
	}

	SectionBox->AddSlot()
		.FillHeight(1.0f)
		[
			DetailsView.ToSharedRef()
		];

	ContentBox->SetContent(SectionBox.ToSharedRef());
}

FReply SGWM_MapDataAssetEditor::OnValidateAssetClicked()
{
	if (UGWM_MapDataAsset* Asset = MapDataAsset.Get())
	{
		Asset->ValidateDataAsset(CachedValidationErrors);
		SelectSection(EGWM_MapEditorSection::Diagnostics);

		GWM_MapWorkbenchInternal::ShowToast(CachedValidationErrors.Num() == 0
			? GWM_ED_LOC("ValidateSuccessToast", "Map data asset validation passed!", "地图数据资产检验全部通过！")
			: GWM_ED_LOC("ValidateFailToast", "Configuration issues detected. Diagnostic report opened.", "地图数据资产检测到配置问题，已打开体检报告。"));
	}
	return FReply::Handled();
}

FReply SGWM_MapDataAssetEditor::OnCaptureBoundsFromLevelClicked()
{
	UGWM_MapDataAsset* Asset = MapDataAsset.Get();
	if (!Asset || !GEditor) return FReply::Handled();

	AGWM_MapBakeBounds* FoundBoundsActor = GWM_MapWorkbenchInternal::FindLevelBakeBoundsActor();
	if (!FoundBoundsActor)
	{
		GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("CaptureFailToast", "No AGWM_MapBakeBounds actor found in active level.", "当前关卡未找到 AGWM_MapBakeBounds 实体。"));
		return FReply::Handled();
	}

	const FGWM_MapBounds CapturedBounds = FoundBoundsActor->GetMapBounds();

	const FScopedTransaction Transaction(GWM_ED_LOC("Tx_CaptureBounds", "Capture Global Map Bounds From Level", "从关卡吸取全局地图边界"));
	Asset->Modify();
	Asset->GlobalMapBounds = CapturedBounds;
	Asset->UpdateBakedPOIsNormalized2D();
	Asset->MarkPackageDirty();
	Asset->ValidateDataAsset(CachedValidationErrors);

	if (DetailsView.IsValid()) DetailsView->ForceRefresh();
	if (CurrentSection == EGWM_MapEditorSection::Diagnostics) RebuildSectionContent();

	GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("CaptureSuccessToast", "Successfully captured bounds from level MapBakeBounds!", "已成功从场景 MapBakeBounds 吸取并更新地图边界！"));
	return FReply::Handled();
}

FReply SGWM_MapDataAssetEditor::OnSaveAssetClicked()
{
	TArray<UPackage*> PackagesToSave;

	if (UGWM_MapDataAsset* Asset = MapDataAsset.Get())
	{
		if (!IsValid(Asset) || !Asset->IsAsset())
		{
			GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("SaveNotAssetToast", "Current object is not a persistent asset and cannot be saved.", "当前对象为临时实例而非持久化资产，无法保存。"));
			return FReply::Handled();
		}

		if (UPackage* Package = Asset->GetOutermost())
		{
			PackagesToSave.AddUnique(Package);
		}
	}
	else if (TSharedPtr<FGWM_MapDataAssetEditorToolkit> Toolkit = EditorToolkit.Pin())
	{
		TArray<UObject*> Saveable;
		Toolkit->CollectSaveableObjects(Saveable);
		for (UObject* Obj : Saveable)
		{
			if (!IsValid(Obj) || !Obj->IsAsset()) continue;
			if (UPackage* Pkg = Obj->GetOutermost()) PackagesToSave.AddUnique(Pkg);
		}
	}

	if (PackagesToSave.Num() == 0)
	{
		GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("SaveNoPackagesToast", "No saveable asset package found.", "未找到可保存的资产包。"));
		return FReply::Handled();
	}

	bool bAnyDirty = false;
	for (const UPackage* Pkg : PackagesToSave)
	{
		if (Pkg && Pkg->IsDirty())
		{
			bAnyDirty = true;
			break;
		}
	}

	if (!bAnyDirty)
	{
		GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("SaveCleanToast", "Asset has no unsaved changes.", "资产当前无未保存修改。"));
		return FReply::Handled();
	}

	TArray<UPackage*> FailedPackages;
	const FEditorFileUtils::EPromptReturnCode SaveResult = FEditorFileUtils::PromptForCheckoutAndSave(
		PackagesToSave,
		/*bCheckDirty=*/ true,
		/*bPromptToSave=*/ false,
		&FailedPackages);

	if (SaveResult == FEditorFileUtils::PR_Success && FailedPackages.Num() == 0)
	{
		GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("SaveSuccessToast", "Asset saved successfully.", "资产已成功保存。"));
	}
	else if (SaveResult == FEditorFileUtils::PR_Cancelled || SaveResult == FEditorFileUtils::PR_Declined)
	{
		GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("SaveCancelledToast", "Asset save was cancelled.", "已取消保存资产。"));
	}
	else
	{
		GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("SaveFailedToast", "Failed to save asset. Check output log or source control status.", "资产保存失败，请检查输出日志或版本控制状态。"), 4.0f);
	}

	return FReply::Handled();
}

FReply SGWM_MapDataAssetEditor::OnQuickAddStandardTileClicked()
{
	UGWM_MapDataAsset* Asset = MapDataAsset.Get();
	if (!Asset) return FReply::Handled();

	const FScopedTransaction Transaction(GWM_ED_LOC("Tx_AddStandardTile", "Add Standard Map Tile", "添加标准地图切片"));
	Asset->Modify();

	FGWM_MapTileConfig NewTile;
	NewTile.WorldCenter = Asset->GlobalMapBounds.Center;
	NewTile.WorldExtent = Asset->GlobalMapBounds.Extent.IsNearlyZero()
		? FVector2D(50000.0f, 50000.0f)
		: Asset->GlobalMapBounds.Extent;
	Asset->MapTiles.Add(NewTile);

	Asset->MarkPackageDirty();
	Asset->ValidateDataAsset(CachedValidationErrors);
	if (DetailsView.IsValid()) DetailsView->ForceRefresh();
	if (CurrentSection == EGWM_MapEditorSection::Diagnostics) RebuildSectionContent();

	return FReply::Handled();
}

FReply SGWM_MapDataAssetEditor::OnAutoGenerateGridTilesClicked()
{
	UGWM_MapDataAsset* Asset = MapDataAsset.Get();
	if (!Asset) return FReply::Handled();

	AGWM_MapBakeBounds* FoundBoundsActor = GWM_MapWorkbenchInternal::FindLevelBakeBoundsActor();

	int32 GridX = 2;
	int32 GridY = 2;
	FGWM_MapBounds EffectiveBounds = Asset->GlobalMapBounds;
	if (FoundBoundsActor)
	{
		GridX = FMath::Clamp(FoundBoundsActor->TileGridX, 1, 16);
		GridY = FMath::Clamp(FoundBoundsActor->TileGridY, 1, 16);
		if (EffectiveBounds.Extent.IsNearlyZero())
		{
			EffectiveBounds = FoundBoundsActor->GetMapBounds();
		}
	}

	if (EffectiveBounds.Extent.IsNearlyZero())
	{
		EffectiveBounds.Extent = FVector2D(50000.0f, 50000.0f);
	}

	if (Asset->MapTiles.Num() > 0)
	{
		const FText ConfirmTitle = GWM_ED_LOC("AutoGenConfirmTitle", "Overwrite Existing Map Tiles?", "确认覆盖现有地图切片？");
		const FText ConfirmMsg = FText::Format(
			GWM_ED_LOC("AutoGenConfirmMsg",
				"This will replace {0} existing tile configuration(s) with a new {1}x{2} ({3} tiles) grid. Continue?",
				"此操作将清空现有的 {0} 块切片配置并生成全新的 {1}x{2}（共 {3} 块）网格切片。是否继续？"),
			FText::AsNumber(Asset->MapTiles.Num()),
			FText::AsNumber(GridX),
			FText::AsNumber(GridY),
			FText::AsNumber(GridX * GridY));

		const EAppReturnType::Type Choice = FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::Yes, ConfirmMsg, ConfirmTitle);
		if (Choice != EAppReturnType::Yes) return FReply::Handled();
	}

	const FScopedTransaction Transaction(GWM_ED_LOC("Tx_AutoGenerateGridTiles", "Auto Generate Grid Map Tiles", "自动生成网格地图切片"));
	Asset->Modify();
	Asset->GlobalMapBounds = EffectiveBounds;
	Asset->MapTiles.Empty(GridX * GridY);

	for (int32 Row = 0; Row < GridY; ++Row)
	{
		for (int32 Col = 0; Col < GridX; ++Col)
		{
			FGWM_MapTileConfig Tile;
			UGWM_MapDataAsset::CalculateGridTilePlacement(Asset->GlobalMapBounds, GridX, GridY, Col, Row, Tile.WorldCenter, Tile.WorldExtent);
			Tile.ZOrder = 0;
			Asset->MapTiles.Add(Tile);
		}
	}

	Asset->UpdateBakedPOIsNormalized2D();
	Asset->MarkPackageDirty();
	Asset->ValidateDataAsset(CachedValidationErrors);
	if (DetailsView.IsValid()) DetailsView->ForceRefresh();
	if (CurrentSection == EGWM_MapEditorSection::Diagnostics) RebuildSectionContent();

	GWM_MapWorkbenchInternal::ShowToast(FText::Format(
		GWM_ED_LOC("AutoGenerateSuccessToast", "Generated {0}x{1} ({2} total) grid tiles aligned to GlobalMapBounds!", "已成功基于全局边界生成 {0}x{1} (共 {2} 块) 标准网格切片！"),
		FText::AsNumber(GridX),
		FText::AsNumber(GridY),
		FText::AsNumber(GridX * GridY)));

	return FReply::Handled();
}

FReply SGWM_MapDataAssetEditor::OnQuickAddCommonPOITagClicked()
{
	UGWM_MapDataAsset* Asset = MapDataAsset.Get();
	if (!Asset) return FReply::Handled();

	struct FCommonPOIPreset
	{
		FGameplayTag Tag;
		FText DisplayName;
	};

	const TArray<FCommonPOIPreset> CommonPresets = {
		{ GWM_Tags::Map::POI::Merchant, LOCTEXT("Preset_Merchant", "Merchant") },
		{ GWM_Tags::Map::POI::Shop, LOCTEXT("Preset_Shop", "Shop") },
		{ GWM_Tags::Map::POI::Town, LOCTEXT("Preset_Town", "Town") },
		{ GWM_Tags::Map::POI::Dungeon, LOCTEXT("Preset_Dungeon", "Dungeon") },
		{ GWM_Tags::Map::POI::QuestTracking, LOCTEXT("Preset_QuestTracking", "Quest Objective") }
	};

	TArray<FCommonPOIPreset> MissingPresets;
	for (const FCommonPOIPreset& Preset : CommonPresets)
	{
		if (!Asset->POIIconConfigs.Contains(Preset.Tag))
		{
			MissingPresets.Add(Preset);
		}
	}

	if (MissingPresets.Num() == 0)
	{
		GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("CommonPOIsAlreadyExist", "All common POI legend tags are already configured.", "常用 POI 图例标签均已配置，无需重复添加。"));
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(GWM_ED_LOC("Tx_AddCommonPOITags", "Add Common POI Legend Tags", "快速补齐常用 POI 图例标签"));
	Asset->Modify();

	for (const FCommonPOIPreset& Preset : MissingPresets)
	{
		FGWM_POIIconConfig Cfg;
		Cfg.DisplayName = Preset.DisplayName;
		Cfg.IconSize = FVector2D(32.0f, 32.0f);
		Cfg.IconColor = FLinearColor::White;
		Asset->POIIconConfigs.Add(Preset.Tag, Cfg);
	}

	Asset->MarkPackageDirty();
	Asset->ValidateDataAsset(CachedValidationErrors);
	if (DetailsView.IsValid()) DetailsView->ForceRefresh();
	if (CurrentSection == EGWM_MapEditorSection::Diagnostics) RebuildSectionContent();

	GWM_MapWorkbenchInternal::ShowToast(FText::Format(
		GWM_ED_LOC("CommonPOIsAddedToast", "Added {0} common POI legend tag(s).", "已补齐 {0} 个常用 POI 图例标签。"),
		FText::AsNumber(MissingPresets.Num())));
	return FReply::Handled();
}

FReply SGWM_MapDataAssetEditor::OnAddQuestTrackingPresetClicked()
{
	UGWM_MapDataAsset* Asset = MapDataAsset.Get();
	if (!Asset) return FReply::Handled();

	if (Asset->POIIconConfigs.Contains(GWM_Tags::Map::POI::QuestTracking))
	{
		GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("QuestPresetExistsToast", "Quest tracking legend preset already exists.", "任务追踪高亮图例预设已存在。"));
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(GWM_ED_LOC("Tx_AddQuestPreset", "Add Quest Tracking Legend Preset", "添加任务追踪高亮图例预设"));
	Asset->Modify();

	FGWM_POIIconConfig Cfg;
	Cfg.DisplayName = LOCTEXT("Preset_QuestObjective", "Quest Objective");
	Cfg.IconSize = FVector2D(40.0f, 40.0f);
	Cfg.IconColor = FLinearColor(1.0f, 0.85f, 0.1f, 1.0f);
	Asset->POIIconConfigs.Add(GWM_Tags::Map::POI::QuestTracking, Cfg);

	Asset->MarkPackageDirty();
	Asset->ValidateDataAsset(CachedValidationErrors);
	if (DetailsView.IsValid()) DetailsView->ForceRefresh();
	if (CurrentSection == EGWM_MapEditorSection::Diagnostics) RebuildSectionContent();

	GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("QuestPresetAddedToast", "Added quest tracking legend preset.", "已添加任务追踪高亮图例预设。"));
	return FReply::Handled();
}

FReply SGWM_MapDataAssetEditor::OnBakeStaticPOIsFromLevelClicked()
{
	UGWM_MapDataAsset* Asset = MapDataAsset.Get();
	if (!Asset) return FReply::Handled();

	UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!EditorWorld)
	{
		GWM_MapWorkbenchInternal::ShowToast(GWM_ED_LOC("NoWorldError", "Failed to access editor world to scan POIs.", "无法获取当前关卡以扫描静态 POI。"));
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(GWM_ED_LOC("Tx_BakeStaticPOIs", "Scan & Bake Level Static POIs", "扫描并烘焙关卡静态 POI"));
	Asset->Modify();

	int32 BakedCount = 0;
	int32 SkippedInvalidPosCount = 0;
	TSet<FGuid> FoundPOIIds;
	TArray<TPair<UGWM_MapPOIComponent*, FGuid>> BakedComponents;

	for (TActorIterator<AActor> It(EditorWorld); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor)) continue;

		TArray<UGWM_MapPOIComponent*> POIComponents;
		Actor->GetComponents<UGWM_MapPOIComponent>(POIComponents);

		for (UGWM_MapPOIComponent* POI : POIComponents)
		{
			if (!IsValid(POI) || !POI->bIsStatic || POI->IsA<UGWM_MapPlayerProxyComponent>()) continue;

			const FVector WorldPos = POI->GetWorldLocation();
			if (WorldPos.ContainsNaN())
			{
				SkippedInvalidPosCount++;
				continue;
			}

			// 若组件尚未持久化设计时 StablePOIId，则立刻生成并写回组件与 Actor 保存，防止 PIE (UEDPIE_0_) 路径名变化导致 GUID 不一致
			if (!POI->StablePOIId.IsValid())
			{
				Actor->Modify();
				POI->Modify();
				POI->StablePOIId = POI->GetStablePOIId();
				if (!POI->StablePOIId.IsValid()) POI->StablePOIId = FGuid::NewGuid();
				POI->MarkPackageDirty();
				Actor->MarkPackageDirty();
			}
			const FGuid POIId = POI->StablePOIId;
			FoundPOIIds.Add(POIId);

			FGWM_BakedPOIEntry* Existing = Asset->BakedStaticPOIs.FindByPredicate([&POIId](const FGWM_BakedPOIEntry& Entry)
			{
				return Entry.StablePOIId == POIId;
			});

			auto PopulateEntry = [POI, &POIId, &WorldPos](FGWM_BakedPOIEntry& TargetEntry)
			{
				TargetEntry.StablePOIId = POIId;
				TargetEntry.POIType = POI->POIType;
				TargetEntry.WorldLocation = WorldPos;
				TargetEntry.LocationName = POI->LocationName;
				TargetEntry.RegionTag = POI->RegionTag;
				TargetEntry.bCanFastTravel = POI->bCanFastTravel;
				TargetEntry.bCanTrack = POI->bCanTrack;
				TargetEntry.bShowOnMiniMap = POI->bShowOnMiniMap;
				TargetEntry.bShowWhenUnrevealed = POI->bShowWhenUnrevealed;
				TargetEntry.ArrivalRadius = POI->ArrivalRadius;
				TargetEntry.DisplayPriority = POI->DisplayPriority;
				TargetEntry.TeleportOffset = POI->TeleportOffset;
				TargetEntry.MinVisibleZoom = POI->MinVisibleZoom;
				TargetEntry.MaxVisibleZoom = POI->MaxVisibleZoom;
			};

			if (!Existing)
			{
				FGWM_BakedPOIEntry NewEntry;
				NewEntry.Normalized2D = POI->CachedNormalized2D;
				PopulateEntry(NewEntry);
				Asset->BakedStaticPOIs.Add(NewEntry);
			}
			else
			{
				PopulateEntry(*Existing);
			}

			BakedComponents.Emplace(POI, POIId);
			BakedCount++;
		}
	}

	const bool bIsPartitioned = EditorWorld->IsPartitionedWorld();
	// 对于非 World Partition 关卡（所有 Actor 均在内存中常驻），清理已被用户删除的陈旧静态 POI
	if (!bIsPartitioned)
	{
		Asset->BakedStaticPOIs.RemoveAll([&FoundPOIIds](const FGWM_BakedPOIEntry& Entry)
		{
			return !FoundPOIIds.Contains(Entry.StablePOIId);
		});
	}

	// 统一复用数据资产的投影换算公式，避免重复实现并自动校验 Bounds/NaN
	Asset->UpdateBakedPOIsNormalized2D();

	// 同步回写关卡组件缓存的归一化坐标（仅在实际变化时 Modify 并脏标）
	for (const TPair<UGWM_MapPOIComponent*, FGuid>& Pair : BakedComponents)
	{
		UGWM_MapPOIComponent* POI = Pair.Key;
		if (!IsValid(POI)) continue;

		const FGWM_BakedPOIEntry* UpdatedEntry = Asset->BakedStaticPOIs.FindByPredicate([&Pair](const FGWM_BakedPOIEntry& Entry)
		{
			return Entry.StablePOIId == Pair.Value;
		});
		if (!UpdatedEntry) continue;

		if (!POI->CachedNormalized2D.Equals(UpdatedEntry->Normalized2D, KINDA_SMALL_NUMBER))
		{
			POI->Modify();
			POI->CachedNormalized2D = UpdatedEntry->Normalized2D;
			POI->MarkPackageDirty();
		}
	}

	Asset->MarkPackageDirty();
	Asset->ValidateDataAsset(CachedValidationErrors);
	if (DetailsView.IsValid()) DetailsView->ForceRefresh();
	if (CurrentSection == EGWM_MapEditorSection::Diagnostics) RebuildSectionContent();

	FFormatNamedArguments Args;
	Args.Add(TEXT("Count"), FText::AsNumber(BakedCount));
	Args.Add(TEXT("Total"), FText::AsNumber(Asset->BakedStaticPOIs.Num()));
	Args.Add(TEXT("Skipped"), FText::AsNumber(SkippedInvalidPosCount));

	FText Msg;
	if (bIsPartitioned)
	{
		Msg = FText::Format(
			GWM_ED_LOC("BakePOISuccessWP",
				"Baked {Count} loaded static POIs (Total: {Total}). World Partition level: only currently loaded cells were scanned; unloaded entries were preserved.",
				"已扫描并烘焙 {Count} 个已加载静态 POI（总计 {Total} 个）。World Partition 关卡仅扫描当前已加载单元，未加载区旧条目已保留。"),
			Args);
	}
	else if (SkippedInvalidPosCount > 0)
	{
		Msg = FText::Format(
			GWM_ED_LOC("BakePOISuccessSkipped",
				"Baked {Count} static POIs (Total: {Total}, Skipped {Skipped} invalid NaN positions).",
				"成功烘焙 {Count} 个静态 POI（总计 {Total} 个，已跳过 {Skipped} 个含非法 NaN 坐标的组件）。"),
			Args);
	}
	else
	{
		Msg = FText::Format(
			GWM_ED_LOC("BakePOISuccess",
				"Successfully baked {Count} static POIs into asset (Total: {Total}).",
				"成功扫描并烘焙 {Count} 个关卡静态 POI 到资产（总计 {Total} 个）。"),
			Args);
	}

	GWM_MapWorkbenchInternal::ShowToast(Msg, 4.5f);
	return FReply::Handled();
}

FReply SGWM_MapDataAssetEditor::OnSimulateTrackingTestClicked()
{
	UGWM_MapDataAsset* Asset = MapDataAsset.Get();
	if (!Asset) return FReply::Handled();

	// 模拟视口 1920x1080 与中心点
	const FVector2D ViewportSize(1920.0f, 1080.0f);
	const FVector2D ScreenCenter = ViewportSize * 0.5f;

	// 模拟屏幕外目标点 (如向右上方偏移)
	const FVector2D SimulatedScreenTarget(2500.0f, -600.0f);
	FVector2D OutClampedIntersection;
	float OutAngleDegrees = 0.0f;

	const bool bClamped = UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		ScreenCenter,
		SimulatedScreenTarget,
		ViewportSize,
		Asset->IndicatorScreenEdgePadding,
		false,
		OutClampedIntersection,
		OutAngleDegrees
	);

	const float SimulatedDistanceCm = 24500.0f; // 245米
	const FText DistText = UGWM_TrackingMath::FormatDistanceText(SimulatedDistanceCm);

	SimulatedTestStatus = FString::Printf(
		TEXT("[SIM-OK] Ray-Box: Clamped=%s | Pos=(%.1f, %.1f) | Angle=%.1f deg | Dist=%s | Arrival=%.0f cm"),
		bClamped ? TEXT("True") : TEXT("False"),
		OutClampedIntersection.X, OutClampedIntersection.Y,
		OutAngleDegrees,
		*DistText.ToString(),
		Asset->TrackingArrivalDistance
	);

	return FReply::Handled();
}

FText SGWM_MapDataAssetEditor::GetAutoGenerateGridButtonText() const
{
	int32 GridX = 2;
	int32 GridY = 2;
	if (const AGWM_MapBakeBounds* BoundsActor = GWM_MapWorkbenchInternal::FindLevelBakeBoundsActor())
	{
		GridX = FMath::Clamp(BoundsActor->TileGridX, 1, 16);
		GridY = FMath::Clamp(BoundsActor->TileGridY, 1, 16);
	}

	return FText::Format(
		GWM_ED_LOC("AutoGenerateTilesBtnFmt", "Auto Generate Grid Tiles ({0}x{1})", "自动生成网格切片 ({0}x{1})"),
		FText::AsNumber(GridX),
		FText::AsNumber(GridY));
}

FText SGWM_MapDataAssetEditor::GetSectionSummaryText(EGWM_MapEditorSection Section) const
{
	UGWM_MapDataAsset* Asset = MapDataAsset.Get();
	if (!Asset) return FText::GetEmpty();

	switch (Section)
	{
	case EGWM_MapEditorSection::GlobalBasics:
		return FText::Format(GWM_ED_LOC("SummBasics", "Center: ({0}, {1}) | Extent: ({2}, {3})", "中心: ({0}, {1}) | 范围: ({2}, {3})"),
			FText::AsNumber(FMath::RoundToInt(Asset->GlobalMapBounds.Center.X)),
			FText::AsNumber(FMath::RoundToInt(Asset->GlobalMapBounds.Center.Y)),
			FText::AsNumber(FMath::RoundToInt(Asset->GlobalMapBounds.Extent.X)),
			FText::AsNumber(FMath::RoundToInt(Asset->GlobalMapBounds.Extent.Y)));
	case EGWM_MapEditorSection::MapTiles:
		return FText::Format(GWM_ED_LOC("SummTiles", "{0} Tile configs", "{0} 个切片配置"), FText::AsNumber(Asset->MapTiles.Num()));
	case EGWM_MapEditorSection::POILegend:
		return FText::Format(GWM_ED_LOC("SummLegend", "{0} Legend entries | {1} Baked POIs", "{0} 个已注册图例 | {1} 个烘焙静态 POI"),
			FText::AsNumber(Asset->POIIconConfigs.Num()),
			FText::AsNumber(Asset->BakedStaticPOIs.Num()));
	case EGWM_MapEditorSection::POITracking:
		return FText::Format(GWM_ED_LOC("SummTracking", "Arrival: {0}cm | Safe Z: +{1}cm", "到达判定: {0}cm | 传送高度: +{1}cm"),
			FText::AsNumber(FMath::RoundToInt(Asset->TrackingArrivalDistance)),
			FText::AsNumber(FMath::RoundToInt(Asset->FastTravelSafetyOffset.Z)));
	case EGWM_MapEditorSection::CustomMarkers:
		return FText::Format(GWM_ED_LOC("SummMarkers", "{0} Marker options", "{0} 个可选标记"), FText::AsNumber(Asset->CustomMarkerOptions.Num()));
	case EGWM_MapEditorSection::Diagnostics:
		return CachedValidationErrors.Num() == 0
			? GWM_ED_LOC("SummDiagOk", "Healthy (0 Errors)", "全部健康 (0 错误)")
			: FText::Format(GWM_ED_LOC("SummDiagFail", "Action Needed ({0} Issues)", "待修复 ({0} 个问题)"), FText::AsNumber(CachedValidationErrors.Num()));
	default:
		return FText::GetEmpty();
	}
}

FText SGWM_MapDataAssetEditor::GetValidationStatusText() const
{
	return CachedValidationErrors.Num() == 0
		? GWM_ED_LOC("HealthOk", "● Healthy", "● 健康")
		: FText::Format(GWM_ED_LOC("HealthBad", "● {0} Issues", "● {0} 个待修复"), FText::AsNumber(CachedValidationErrors.Num()));
}

FSlateColor SGWM_MapDataAssetEditor::GetValidationStatusColor() const
{
	return CachedValidationErrors.Num() == 0
		? FSlateColor(FLinearColor(0.2f, 0.85f, 0.3f))
		: FSlateColor(FLinearColor(1.0f, 0.4f, 0.3f));
}

#undef LOCTEXT_NAMESPACE
