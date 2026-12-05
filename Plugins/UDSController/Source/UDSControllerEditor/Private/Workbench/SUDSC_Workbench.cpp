// Copyright @Cooker Dev

#include "Workbench/SUDSC_Workbench.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Solvers/UDSC_ProfileBindings.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "DetailsViewArgs.h"
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IDesktopPlatform.h"
#include "IDetailsView.h"
#include "Library/UDSC_ClimateDataImporter.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/SUDSC_ClimateViews.h"
#include "Workbench/SUDSC_ParamPanel.h"
#include "Workbench/UDSC_PreviewSession.h"
#include "Workbench/UDSC_ViewportFocus.h"

#define LOCTEXT_NAMESPACE "SUDSC_Workbench"

namespace
{
	struct FCityPreset
	{
		const TCHAR* Name;
		double Latitude;
		double Longitude;
		double TimeZone;
	};

	const FCityPreset GCities[] =
	{
		{ TEXT("巴黎"),       48.8566,   2.3522,  1.0 },
		{ TEXT("伦敦"),       51.5074,  -0.1278,  0.0 },
		{ TEXT("莫斯科"),     55.7558,  37.6173,  3.0 },
		{ TEXT("开罗"),       30.0444,  31.2357,  2.0 },
		{ TEXT("北京"),       39.9042, 116.4074,  8.0 },
		{ TEXT("上海"),       31.2304, 121.4737,  8.0 },
		{ TEXT("东京"),       35.6762, 139.6503,  9.0 },
		{ TEXT("悉尼"),      -33.8688, 151.2093, 10.0 },
		{ TEXT("纽约"),       40.7128, -74.0060, -5.0 },
		{ TEXT("洛杉矶"),     34.0522,-118.2437, -8.0 },
		{ TEXT("雷克雅未克"), 64.1466, -21.9426,  0.0 },
	};

	const FSlateBrush* WhiteBrush() { return FAppStyle::GetBrush(TEXT("WhiteBrush")); }

	FText NavLabel(int32 Page)
	{
		switch (Page)
		{
		case 0: return LOCTEXT("NavPresets", "起点预设");
		case 1: return LOCTEXT("NavClouds", "云层");
		case 2: return LOCTEXT("NavCelestial", "日月星空");
		case 3: return LOCTEXT("NavAtmosphere", "大气与雾");
		case 4: return LOCTEXT("NavSurface", "地表与风");
		case 5: return LOCTEXT("NavClimate", "气候");
		default: return LOCTEXT("NavCalendar", "日历");
		}
	}

	FText NavSubtitle(int32 Page)
	{
		switch (Page)
		{
		case 0: return LOCTEXT("NavPresetsSub", "一键套用氛围，再微调");
		case 1: return LOCTEXT("NavCloudsSub", "云量、云速、云向");
		case 2: return LOCTEXT("NavCelestialSub", "月亮、星空、极光");
		case 3: return LOCTEXT("NavAtmosphereSub", "体积雾、朝霞晚霞");
		case 4: return LOCTEXT("NavSurfaceSub", "风、地面湿度积雪");
		case 5: return LOCTEXT("NavClimateSub", "地理、天气列表、概率");
		default: return LOCTEXT("NavCalendarSub", "日历模式与月历预览");
		}
	}
}

// ================================================================================================
// 生命周期
// ================================================================================================

void SUDSC_Workbench::Construct(const FArguments& InArgs)
{
	(void)InArgs;
	Session = MakeShared<FUDSC_PreviewSession>();
	ViewportFocus = MakeShared<FUDSC_ViewportFocus>();
	SessionRestoredHandle = Session->OnSessionRestored.AddSP(this, &SUDSC_Workbench::HandleSessionRestored);
	SessionEndedHandle = Session->OnSessionEnded.AddSP(this, &SUDSC_Workbench::HandleSessionEnded);
	PostUndoRedoHandle = FEditorDelegates::PostUndoRedo.AddSP(this, &SUDSC_Workbench::HandlePostUndoRedo);
	Session->Begin();
	RefreshStatus();

	for (const FCityPreset& City : GCities) CityOptions.Add(MakeShared<FString>(City.Name));

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ BuildTopBar() ]
		+ SVerticalBox::Slot().AutoHeight()[ BuildTimeBar() ]
		+ SVerticalBox::Slot().FillHeight(1.0f)
		[
			SNew(SSplitter)
			+ SSplitter::Slot().Value(0.22f)
			[
				SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder"))).Padding(FMargin(4.0f, 6.0f))
				[
					BuildNav()
				]
			]
			+ SSplitter::Slot().Value(0.78f)
			[
				SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder"))).Padding(FMargin(10.0f))
				[
					SAssignNew(ContentBox, SBox)
				]
			]
		]
	];

	SelectPage(PagePresets);
}

SUDSC_Workbench::~SUDSC_Workbench()
{
	if (PostUndoRedoHandle.IsValid())
	{
		FEditorDelegates::PostUndoRedo.Remove(PostUndoRedoHandle);
		PostUndoRedoHandle.Reset();
	}
	if (Session.IsValid())
	{
		if (SessionRestoredHandle.IsValid())
		{
			Session->OnSessionRestored.Remove(SessionRestoredHandle);
			SessionRestoredHandle.Reset();
		}
		if (SessionEndedHandle.IsValid())
		{
			Session->OnSessionEnded.Remove(SessionEndedHandle);
			SessionEndedHandle.Reset();
		}
	}
	if (PlayTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PlayTicker);
		PlayTicker.Reset();
	}
	bPlaying = false;
	if (ViewportFocus) ViewportFocus->Shutdown();
	if (Session.IsValid()) Session->End();
}

void SUDSC_Workbench::FocusAsset(UObject* Asset)
{
	if (!Asset) return;
	if (UUDSC_SkyWeatherProfile* AsProfile = Cast<UUDSC_SkyWeatherProfile>(Asset))
	{
		Profile = AsProfile;
		if (Session.IsValid()) Session->ApplyProfile(AsProfile);
		CurrentPage = PageClouds;
		RebuildAll();
	}
	else if (UUDSC_ClimateProfileAsset* AsClimate = Cast<UUDSC_ClimateProfileAsset>(Asset))
	{
		Climate = AsClimate;
		CurrentPage = PageClimate;
		RebuildAll();
	}
	else if (UUDSC_CalendarConfigAsset* AsCalendar = Cast<UUDSC_CalendarConfigAsset>(Asset))
	{
		Calendar = AsCalendar;
		CurrentPage = PageCalendar;
		RebuildAll();
	}
}

void SUDSC_Workbench::RebuildAll()
{
	RebuildWeatherChips();
	SelectPage(CurrentPage);
}

// ================================================================================================
// 顶栏 / 时间栏 / 导航
// ================================================================================================

TSharedRef<SWidget> SUDSC_Workbench::BuildTopBar()
{
	auto MakePicker = [this](const FText& Label, const UClass* Class, TFunction<UObject*()> Getter, FOnSetObject OnChanged) -> TSharedRef<SWidget>
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(STextBlock).Text(Label).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(SObjectPropertyEntryBox)
				.AllowedClass(Class)
				.AllowClear(true)
				.DisplayThumbnail(false)
				.DisplayUseSelected(true)
				.DisplayBrowse(true)
				.ObjectPath_Lambda([Getter]() { const UObject* Object = Getter(); return Object ? Object->GetPathName() : FString(); })
				.OnObjectChanged(OnChanged)
			];
	};

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f, 8.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 16.0f, 0.0f)
				[
					SNew(STextBlock).Text(LOCTEXT("Title", "UDSC 环境工作台")).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.LargeFont")))
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text_Raw(this, &SUDSC_Workbench::GetStatusText)
					.ColorAndOpacity_Raw(this, &SUDSC_Workbench::GetStatusColor)
					.ToolTipText_Raw(this, &SUDSC_Workbench::GetStatusTooltip)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f)
				[
					SNew(SCheckBox)
					.ToolTipText(LOCTEXT("LockCameraTip", "开启后松手不回原机位，方便连续微调。"))
					.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { if (ViewportFocus) ViewportFocus->SetLocked(State == ECheckBoxState::Checked); })
					[
						SNew(STextBlock).Text(LOCTEXT("LockCamera", "锁定机位"))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f)
				[
					SNew(SButton).Text(LOCTEXT("Reconnect", "重新连接"))
					.ToolTipText(LOCTEXT("ReconnectTip", "重新查找关卡里的 UDS / UDW（换了关卡后使用）。"))
					.OnClicked_Lambda([this]() { ReconnectPreview(); return FReply::Handled(); })
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f)
				[
					SNew(SButton).Text(LOCTEXT("RestorePreview", "还原预览"))
					.ToolTipText(LOCTEXT("RestorePreviewTip", "把关卡里的天空和天气恢复成打开工作台之前的样子（不影响资产）。"))
					.OnClicked_Lambda([this]() { if (Session.IsValid()) Session->Restore(); return FReply::Handled(); })
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f)
				[
					SNew(SButton).Text(LOCTEXT("Save", "保存资产"))
					.OnClicked_Lambda([this]() { SaveAssets(); return FReply::Handled(); })
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 12.0f, 0.0f)
				[
					MakePicker(LOCTEXT("PickProfile", "天空外观"), UUDSC_SkyWeatherProfile::StaticClass(),
						[this]() -> UObject* { return Profile.Get(); },
						FOnSetObject::CreateSP(this, &SUDSC_Workbench::OnProfilePicked))
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 12.0f, 0.0f)
				[
					MakePicker(LOCTEXT("PickClimate", "气候"), UUDSC_ClimateProfileAsset::StaticClass(),
						[this]() -> UObject* { return Climate.Get(); },
						FOnSetObject::CreateSP(this, &SUDSC_Workbench::OnClimatePicked))
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					MakePicker(LOCTEXT("PickCalendar", "日历"), UUDSC_CalendarConfigAsset::StaticClass(),
						[this]() -> UObject* { return Calendar.Get(); },
						FOnSetObject::CreateSP(this, &SUDSC_Workbench::OnCalendarPicked))
				]
			]
		];
}

TSharedRef<SWidget> SUDSC_Workbench::BuildTimeBar()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f, 6.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(STextBlock).Text(LOCTEXT("TimeLabel", "时间")).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(SSlider)
					.MinValue(0.0f)
					.MaxValue(24.0f)
					.Value_Lambda([this]() { return Session.IsValid() ? Session->GetTimeHours() : 8.0f; })
					.OnValueChanged_Lambda([this](float Hours) { if (Session.IsValid()) Session->SetTimeHours(Hours); })
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f)
				[
					SNew(STextBlock).Text_Lambda([this]()
					{
						const float Hours = Session.IsValid() ? Session->GetTimeHours() : 8.0f;
						const int32 Minutes = FMath::RoundToInt(Hours * 60.0f) % (24 * 60);
						return FText::AsCultureInvariant(FString::Printf(TEXT("%02d:%02d"), Minutes / 60, Minutes % 60));
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f)
				[
					SNew(SButton)
					.Text_Lambda([this]() { return bPlaying ? LOCTEXT("Pause", "暂停") : LOCTEXT("Play", "播放昼夜"); })
					.OnClicked_Lambda([this]() { SetPlaying(!bPlaying); return FReply::Handled(); })
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(STextBlock).Text(LOCTEXT("Speed", "速度")).ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(70.0f)
					[
						SNew(SSpinBox<float>)
						.MinValue(0.1f).MaxValue(12.0f).Delta(0.1f)
						.ToolTipText(LOCTEXT("SpeedTip", "每秒走过的游戏小时数。"))
						.Value_Lambda([this]() { return PlaySpeedHoursPerSecond; })
						.OnValueChanged_Lambda([this](float V) { PlaySpeedHoursPerSecond = V; })
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(STextBlock).Text(LOCTEXT("WeatherLabel", "天气")).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					SAssignNew(WeatherChipsBox, SVerticalBox)
				]
			]
		];
}

TSharedRef<SWidget> SUDSC_Workbench::BuildNav()
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	for (int32 Page = 0; Page < PageCount; ++Page)
	{
		Box->AddSlot().AutoHeight().Padding(2.0f)
		[
			SNew(SButton)
			.HAlign(HAlign_Left)
			.ContentPadding(FMargin(8.0f, 6.0f))
			.ButtonColorAndOpacity_Lambda([this, Page]() -> FSlateColor
			{
				return CurrentPage == Page ? FSlateColor(FLinearColor(0.15f, 0.45f, 0.95f)) : FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.5f));
			})
			.OnClicked_Lambda([this, Page]() { SelectPage(Page); return FReply::Handled(); })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(NavLabel(Page)).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(NavSubtitle(Page)).ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
		];
		if (Page == PagePresets || Page == PageSurface)
		{
			Box->AddSlot().AutoHeight().Padding(0.0f, 4.0f)[ SNew(SBox).HeightOverride(1.0f)[ SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.12f)) ] ];
		}
	}
	return SNew(SScrollBox) + SScrollBox::Slot()[ Box ];
}

void SUDSC_Workbench::SelectPage(int32 Page)
{
	if (bIsBuildingPage) return;
	TGuardValue<bool> BuildingGuard(bIsBuildingPage, true);
	CurrentPage = FMath::Clamp(Page, 0, PageCount - 1);
	if (ContentBox.IsValid()) ContentBox->SetContent(BuildPage(CurrentPage));
}

TSharedRef<SWidget> SUDSC_Workbench::BuildPage(int32 Page)
{
	switch (Page)
	{
	case PagePresets: return BuildPresetsPage();
	case PageClouds:
	case PageCelestial:
	case PageAtmosphere:
	case PageSurface: return BuildSkyPanelPage(Page);
	case PageClimate: return BuildClimatePage();
	default: return BuildCalendarPage();
	}
}

TSharedRef<SWidget> SUDSC_Workbench::WrapPage(const FText& Title, const FText& Description, TSharedRef<SWidget> Content)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Text(Title).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.LargeFont")))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 10.0f)
		[
			SNew(STextBlock).Text(Description).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]
		+ SVerticalBox::Slot().FillHeight(1.0f)
		[
			SNew(SScrollBox) + SScrollBox::Slot()[ Content ]
		];
}

TSharedRef<SWidget> SUDSC_Workbench::BuildMessagePage(const FText& Message)
{
	return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(Message).AutoWrapText(true).Justification(ETextJustify::Center).ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
}

TSharedRef<SWidget> SUDSC_Workbench::MakeSectionTitle(const FText& Title)
{
	return SNew(SBox).Padding(FMargin(0.0f, 14.0f, 0.0f, 6.0f))
		[
			SNew(STextBlock).Text(Title).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
		];
}

TSharedRef<SWidget> SUDSC_Workbench::MakeFilteredDetails(UObject* Object, const TArray<FName>& VisibleNames, float MaxHeight, FSimpleDelegate OnChanged)
{
	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	FDetailsViewArgs Args;
	Args.bAllowSearch = false;
	Args.bShowOptions = false;
	Args.bHideSelectionTip = true;
	Args.bAllowFavoriteSystem = false;
	Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;

	TSharedRef<IDetailsView> View = PropertyModule.CreateDetailView(Args);
	View->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateLambda([VisibleNames](const FPropertyAndParent& PropertyAndParent)
	{
		if (VisibleNames.Contains(PropertyAndParent.Property.GetFName())) return true;
		for (const FProperty* Parent : PropertyAndParent.ParentProperties) if (Parent && VisibleNames.Contains(Parent->GetFName())) return true;
		return false;
	}));
	if (OnChanged.IsBound())
	{
		View->OnFinishedChangingProperties().AddLambda([OnChanged](const FPropertyChangedEvent&)
		{
			OnChanged.ExecuteIfBound();
		});
	}
	View->SetObject(Object);
	return SNew(SBox).MaxDesiredHeight(MaxHeight)[ View ];
}

// ================================================================================================
// 起点预设页
// ================================================================================================

TSharedRef<SWidget> SUDSC_Workbench::BuildPresetsPage()
{
	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);

	FAssetRegistryModule& RegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	TArray<FAssetData> Assets;
	RegistryModule.Get().GetAssetsByPath(FName(TEXT("/UDSController/Presets")), Assets, /*bRecursive*/ true);
	const FTopLevelAssetPath ProfileClassPath = UUDSC_SkyWeatherProfile::StaticClass()->GetClassPathName();
	Assets.RemoveAll([&ProfileClassPath](const FAssetData& Data) { return Data.AssetClassPath != ProfileClassPath; });
	Assets.Sort([](const FAssetData& A, const FAssetData& B) { return A.AssetName.LexicalLess(B.AssetName); });

	if (Assets.IsEmpty())
	{
		List->AddSlot().AutoHeight().Padding(0.0f, 8.0f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.Text(LOCTEXT("NoPresets", "还没有起点预设。在插件内容目录 /UDSController/Presets 下放置“天空外观”资产，它们会出现在这里。"))
		];
	}

	for (const FAssetData& Asset : Assets)
	{
		List->AddSlot().AutoHeight().Padding(0.0f, 3.0f)
		[
			SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder"))).Padding(FMargin(10.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(FText::AsCultureInvariant(Asset.AssetName.ToString())).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("ApplyPreset", "套用到当前天空外观"))
					.ToolTipText(LOCTEXT("ApplyPresetTip", "把这个预设的全部参数复制到当前选择的天空外观资产（可撤销）。"))
					.IsEnabled_Lambda([this]() { return Profile.IsValid(); })
					.OnClicked_Lambda([this, Asset]() { ApplyPreset(Asset); return FReply::Handled(); })
				]
			]
		];
	}

	return WrapPage(LOCTEXT("PresetsTitle", "起点预设"),
		LOCTEXT("PresetsDesc", "从最接近想要氛围的预设开始，再到云层、日月星空、大气、地表页里微调。套用后可以 Ctrl+Z 撤销。"),
		List);
}

void SUDSC_Workbench::ApplyPreset(const FAssetData& PresetAsset)
{
	UUDSC_SkyWeatherProfile* Target = Profile.Get();
	const UUDSC_SkyWeatherProfile* Source = Cast<UUDSC_SkyWeatherProfile>(PresetAsset.GetAsset());
	if (!IsValid(Target) || !IsValid(Source)) return;

	{
		const FScopedTransaction Transaction(LOCTEXT("ApplyPresetTransaction", "套用天空外观预设"));
		Target->Modify();
		Target->PreEditChange(nullptr);
		Target->Clouds = Source->Clouds;
		Target->Celestial = Source->Celestial;
		Target->AtmosphereAndFog = Source->AtmosphereAndFog;
		Target->SurfaceAndWind = Source->SurfaceAndWind;
		Target->PostEditChange();
		Target->MarkPackageDirty();
	}

	if (Session.IsValid())
	{
		Session->ApplyProfile(Target);
		Session->HardRefresh();
	}
}

// ================================================================================================
// 天空参数页（云层 / 日月星空 / 大气与雾 / 地表与风）
// ================================================================================================

TSharedRef<SWidget> SUDSC_Workbench::BuildSkyPanelPage(int32 Page)
{
	UUDSC_SkyWeatherProfile* Target = Profile.Get();
	if (!Target) return BuildMessagePage(LOCTEXT("NoProfile", "请先在顶部“天空外观”里选择一个资产。"));

	const UStruct* StructType = nullptr;
	void* Container = nullptr;
	FText Description;
	switch (Page)
	{
	case PageClouds:
		StructType = FUDSC_CloudParameters::StaticStruct();
		Container = &Target->Clouds;
		Description = LOCTEXT("CloudsDesc", "拖动参数时，视口会自动仰拍天空；松手后回到原来的视角。");
		break;
	case PageCelestial:
		StructType = FUDSC_CelestialParameters::StaticStruct();
		Container = &Target->Celestial;
		Description = LOCTEXT("CelestialDesc", "月亮、星空、极光。调月亮时视口会转向月亮。真实日月星推算在“气候”页的“地理与太阳”里设置。");
		break;
	case PageAtmosphere:
		StructType = FUDSC_AtmosphereParameters::StaticStruct();
		Container = &Target->AtmosphereAndFog;
		Description = LOCTEXT("AtmosphereDesc", "体积雾和朝霞晚霞。调朝霞晚霞时视口会转向太阳。");
		break;
	default:
		StructType = FUDSC_SurfaceWindParameters::StaticStruct();
		Container = &Target->SurfaceAndWind;
		Description = LOCTEXT("SurfaceDesc", "风、地面湿度、积雪、积尘。调地面参数时视口会俯拍地面。");
		break;
	}

	return WrapPage(NavLabel(Page), Description,
		SNew(SUDSC_ParamPanel)
		.Owner(Target)
		.Struct(StructType)
		.Container(Container)
		.OnChanged(FSimpleDelegate::CreateSP(this, &SUDSC_Workbench::HandleSkyParamChanged))
		.OnDragBegin(FUDSC_OnParamDragBegin::CreateSP(this, &SUDSC_Workbench::HandleDragBegin))
		.OnDragEnd(FSimpleDelegate::CreateSP(this, &SUDSC_Workbench::HandleDragEnd)));
}

void SUDSC_Workbench::HandleSkyParamChanged()
{
	if (Session.IsValid() && Profile.IsValid()) Session->ApplyProfile(Profile.Get());
}

void SUDSC_Workbench::HandleClimatePaletteChanged()
{
	RebuildWeatherChips();
	if (Chart.IsValid()) Chart->Refresh();
	RunSimulation(false);
}

void SUDSC_Workbench::HandleClimateRulesChanged()
{
	RunSimulation(false);
}

void SUDSC_Workbench::HandleSessionRestored()
{
	SetPlaying(false);
	RefreshStatus();
}

void SUDSC_Workbench::HandleSessionEnded()
{
	SetPlaying(false);
	RefreshStatus();
}

void SUDSC_Workbench::HandlePostUndoRedo()
{
	if (Session.IsValid() && Session->IsActive() && Profile.IsValid())
	{
		Session->ApplyProfile(Profile.Get());
		Session->HardRefresh();
	}
	RebuildWeatherChips();
	if (Chart.IsValid()) Chart->Refresh();
	if (CurrentPage == PageClimate) RunSimulation(false);
	if (CurrentPage == PageCalendar) RebuildCalendarGrid();
}

void SUDSC_Workbench::HandleDragBegin(EUDSC_Focus Focus)
{
	if (ViewportFocus && Session.IsValid()) ViewportFocus->Begin(Focus, Session);
}

void SUDSC_Workbench::HandleDragEnd()
{
	if (ViewportFocus) ViewportFocus->End();
	if (Session.IsValid()) Session->HardRefresh();
}

// ================================================================================================
// 气候页
// ================================================================================================

TSharedRef<SWidget> SUDSC_Workbench::BuildClimatePage()
{
	UUDSC_ClimateProfileAsset* Asset = Climate.Get();
	if (!Asset) return BuildMessagePage(LOCTEXT("NoClimate", "请先在顶部“气候”里选择一个资产。"));

	Chart = SNew(SUDSC_ClimateChart);
	Chart->SetClimate(Asset);
	SimStrip = SNew(SUDSC_WeatherSimStrip);
	SimStatsText = SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground());
	BakeResultText = SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground());

	TSharedRef<SVerticalBox> Page = SNew(SVerticalBox);

	// 1. 地理位置
	Page->AddSlot().AutoHeight()[ MakeSectionTitle(LOCTEXT("GeoTitle", "地理位置与太阳")) ];
	Page->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(STextBlock).Text(LOCTEXT("CityLabel", "城市预设"))
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(180.0f)
			[
				SNew(SComboBox<TSharedPtr<FString>>)
				.OptionsSource(&CityOptions)
				.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item) -> TSharedRef<SWidget> { return SNew(STextBlock).Text(FText::AsCultureInvariant(*Item)); })
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> Item, ESelectInfo::Type) { if (Item.IsValid()) ApplyCity(*Item); })
				[
					SNew(STextBlock).Text(LOCTEXT("PickCity", "选择城市…"))
				]
			]
		]
	];
	Page->AddSlot().AutoHeight()
	[
		SNew(SUDSC_ParamPanel)
		.Owner(Asset)
		.Struct(FUDSC_SolarSimulationSettings::StaticStruct())
		.Container(&Asset->Geography)
	];
	Page->AddSlot().AutoHeight().Padding(0.0f, 6.0f)
	[
		SNew(STextBlock)
		.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		.Text_Lambda([this]() -> FText
		{
			const UUDSC_ClimateProfileAsset* Current = Climate.Get();
			if (!Current) return FText::GetEmpty();
			const FUDSC_SolarSimulationSettings& Geo = Current->Geography;
			auto Describe = [&Geo](int32 DayOfYear) -> FString
			{
				double Rise = 0.0, Set = 0.0;
				if (!UDSC_SunMath::ComputeSunriseSunset(Geo.Latitude, Geo.Longitude, Geo.TimeZone, DayOfYear, Rise, Set)) return TEXT("极昼或极夜");
				return FString::Printf(TEXT("日出 %s · 日落 %s"), *UDSC_SunMath::FormatHours(Rise), *UDSC_SunMath::FormatHours(Set));
			};
			return FText::AsCultureInvariant(FString::Printf(TEXT("夏至：%s      冬至：%s"), *Describe(172), *Describe(355)));
		})
	];

	// 2. 天气调色板
	Page->AddSlot().AutoHeight()[ MakeSectionTitle(LOCTEXT("PaletteTitle", "天气列表（调色板）")) ];
	Page->AddSlot().AutoHeight()
	[
		MakeFilteredDetails(
			Asset,
			{ GET_MEMBER_NAME_CHECKED(UUDSC_ClimateProfileAsset, WeatherPalette) },
			320.0f,
			FSimpleDelegate::CreateSP(this, &SUDSC_Workbench::HandleClimatePaletteChanged))
	];

	// 3. 数据来源
	Page->AddSlot().AutoHeight()[ MakeSectionTitle(LOCTEXT("SourceTitle", "概率数据来源")) ];
	Page->AddSlot().AutoHeight()
	[
		SNew(SUDSC_ParamPanel)
		.Owner(Asset)
		.Struct(UUDSC_ClimateProfileAsset::StaticClass())
		.Container(Asset)
		.OnChanged(FSimpleDelegate::CreateSP(this, &SUDSC_Workbench::HandleClimateRulesChanged))
	];
	Page->AddSlot().AutoHeight()
	[
		MakeFilteredDetails(Asset, { GET_MEMBER_NAME_CHECKED(UUDSC_ClimateProfileAsset, ProbabilityDataTable), GET_MEMBER_NAME_CHECKED(UUDSC_ClimateProfileAsset, ExternalJsonRelativePath) }, 140.0f)
	];
	Page->AddSlot().AutoHeight().Padding(0.0f, 6.0f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SButton)
			.Text(LOCTEXT("Bake", "烘焙数据表"))
			.ToolTipText(LOCTEXT("BakeTip", "把上面的 Excel / CSV 数据表校验并烘焙成全年概率，写入这个资产。"))
			.OnClicked_Lambda([this]()
			{
				UUDSC_ClimateProfileAsset* Current = Climate.Get();
				if (!IsValid(Current)) return FReply::Handled();
				FString Error;
				const bool bOk = UUDSC_ClimateDataImporter::BakeClimateFromDataTable(Current, Current->ProbabilityDataTable, Error);
				const FText ResultMsg = bOk
					? FText::Format(LOCTEXT("BakeOkFmt", "数据表烘焙成功（共 {0} 天）。"), FText::AsNumber(Current->CompiledEntries.Num()))
					: FText::Format(LOCTEXT("BakeFailFmt", "烘焙失败：{0}"), FText::FromString(Error));
				if (BakeResultText.IsValid()) BakeResultText->SetText(ResultMsg);
				ShowWorkbenchNotification(ResultMsg, bOk);
				if (bOk)
				{
					RebuildWeatherChips();
					if (Chart.IsValid()) Chart->SetClimate(Current);
					RunSimulation(false);
				}
				return FReply::Handled();
			})
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SButton)
			.Text(LOCTEXT("ImportExternalJson", "从外部 JSON 导入并烘焙..."))
			.ToolTipText(LOCTEXT("ImportExternalJsonTip", "选择磁盘上的气候 JSON 文件（Schema v2 或 Legacy v1），非破坏性校验后烘焙进当前资产。"))
			.OnClicked_Lambda([this]() { ImportExternalJson(/*bForcePickFile*/ true); return FReply::Handled(); })
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SButton)
			.Text(LOCTEXT("RebakeExternalJson", "重新烘焙当前 JSON"))
			.ToolTipText(LOCTEXT("RebakeExternalJsonTip", "按“JSON 路径”重新读取并烘焙外部 JSON（路径为空时打开文件选择框）。"))
			.OnClicked_Lambda([this]() { ImportExternalJson(/*bForcePickFile*/ false); return FReply::Handled(); })
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(10.0f, 0.0f)
		[
			BakeResultText.ToSharedRef()
		]
	];

	// 4. 天气连续性 + 模拟
	Page->AddSlot().AutoHeight()[ MakeSectionTitle(LOCTEXT("ContinuityTitle", "天气连续性")) ];
	Page->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
	[
		SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())
		.Text(LOCTEXT("ContinuityDesc", "这些倍率比较抽象，改完点下面的“模拟”，直接看一段时间的天气走势：同色段越长，天气越“黏”。"))
	];
	Page->AddSlot().AutoHeight()
	[
		SNew(SUDSC_ParamPanel)
		.Owner(Asset)
		.Struct(FUDSC_WeatherContinuityRules::StaticStruct())
		.Container(&Asset->ContinuityRules)
		.OnChanged(FSimpleDelegate::CreateSP(this, &SUDSC_Workbench::HandleClimateRulesChanged))
	];
	Page->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 4.0f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(STextBlock).Text(LOCTEXT("SimMonth", "从几月开始"))
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(60.0f)
			[
				SNew(SSpinBox<int32>).MinValue(1).MaxValue(12).Delta(1)
				.Value_Lambda([this]() { return SimMonth; })
				.OnValueChanged_Lambda([this](int32 V) { SimMonth = V; })
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(10.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SButton).Text(LOCTEXT("Simulate", "模拟 30 天"))
			.ToolTipText(LOCTEXT("SimulateTip", "用当前的概率和连续性规则模拟 30 天，换一组随机数。"))
			.OnClicked_Lambda([this]() { RunSimulation(true); return FReply::Handled(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f)
		[
			SNew(SButton).Text(LOCTEXT("SimulateAgain", "同一组随机数再模拟"))
			.ToolTipText(LOCTEXT("SimulateAgainTip", "保持随机数不变，只看改了规则之后的差别。"))
			.OnClicked_Lambda([this]() { RunSimulation(false); return FReply::Handled(); })
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(10.0f, 0.0f)
		[
			SimStatsText.ToSharedRef()
		]
	];
	Page->AddSlot().AutoHeight()[ SNew(SBox).HeightOverride(48.0f)[ SimStrip.ToSharedRef() ] ];

	// 5. 全年概率
	Page->AddSlot().AutoHeight()[ MakeSectionTitle(LOCTEXT("ChartTitle", "全年天气概率")) ];
	Page->AddSlot().AutoHeight()[ SNew(SBox).HeightOverride(170.0f)[ Chart.ToSharedRef() ] ];

	// 图例
	TSharedRef<SWrapBox> Legend = SNew(SWrapBox).UseAllottedSize(true);
	for (uint8 Family = 0; Family <= static_cast<uint8>(EUDSC_WeatherFamily::Custom); ++Family)
	{
		Legend->AddSlot().Padding(0.0f, 4.0f, 14.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SBox).WidthOverride(12.0f).HeightOverride(12.0f)[ SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(UDSC_WorkbenchColors::ForFamily(Family)) ]
			]
			+ SHorizontalBox::Slot().AutoWidth()[ SNew(STextBlock).Text(UDSC_WorkbenchColors::FamilyLabel(Family)) ]
		];
	}
	Page->AddSlot().AutoHeight()[ Legend ];

	RunSimulation(false);

	return WrapPage(LOCTEXT("ClimateTitle", "气候"),
		LOCTEXT("ClimateDesc", "地理位置决定日出日落；天气列表是这个地区会出现的全部天气；连续性规则决定天气是否成段持续。"),
		Page);
}

void SUDSC_Workbench::RunSimulation(bool bNewSeed)
{
	if (bNewSeed) SimSeed = FMath::Rand();
	const UUDSC_ClimateProfileAsset* Asset = Climate.Get();
	if (!SimStrip.IsValid() || !Asset) return;

	const bool bOk = SimStrip->Simulate(Asset, 2026, SimMonth, 30, SimSeed);
	if (!SimStatsText.IsValid()) return;
	if (!bOk)
	{
		SimStatsText->SetText(LOCTEXT("SimFailed", "无法模拟：天气列表为空或没有概率数据。"));
		return;
	}
	SimStatsText->SetText(FText::AsCultureInvariant(FString::Printf(TEXT("30 天共 %d 个时段，天气切换 %d 次（越少越“黏”）"), SimStrip->GetSlotCount(), SimStrip->GetChangeCount())));
}

void SUDSC_Workbench::ApplyCity(const FString& CityName)
{
	UUDSC_ClimateProfileAsset* Asset = Climate.Get();
	if (!IsValid(Asset)) return;
	for (const FCityPreset& City : GCities)
	{
		if (CityName != City.Name) continue;
		{
			const FScopedTransaction Transaction(LOCTEXT("ApplyCityTransaction", "套用城市地理位置"));
			Asset->Modify();
			Asset->PreEditChange(nullptr);
			Asset->Geography.Latitude = static_cast<float>(City.Latitude);
			Asset->Geography.Longitude = static_cast<float>(City.Longitude);
			Asset->Geography.TimeZone = static_cast<float>(City.TimeZone);
			Asset->PostEditChange();
			Asset->MarkPackageDirty();
		}
		return;
	}
}

void SUDSC_Workbench::ImportExternalJson(bool bForcePickFile)
{
	UUDSC_ClimateProfileAsset* Current = Climate.Get();
	if (!IsValid(Current)) return;

	FString TargetPath = Current->ExternalJsonRelativePath.TrimStartAndEnd();
	bool bPickedNewFile = false;
	if (bForcePickFile || TargetPath.IsEmpty())
	{
		IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
		if (!DesktopPlatform) return;

		FString DefaultDir = FPaths::ProjectContentDir();
		if (!TargetPath.IsEmpty())
		{
			FString Candidate = FPaths::IsRelative(TargetPath) ? FPaths::Combine(FPaths::ProjectContentDir(), TargetPath) : TargetPath;
			Candidate = FPaths::ConvertRelativePathToFull(FPaths::GetPath(Candidate));
			if (FPaths::DirectoryExists(Candidate)) DefaultDir = Candidate;
		}

		const void* ParentWindowHandle = FSlateApplication::IsInitialized()
			? FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared())
			: nullptr;

		TArray<FString> OutFilenames;
		const bool bChosen = DesktopPlatform->OpenFileDialog(
			ParentWindowHandle,
			LOCTEXT("OpenClimateJsonDialogTitle", "选择气候概率 JSON 文件").ToString(),
			DefaultDir,
			TEXT(""),
			TEXT("Climate JSON (*.json)|*.json"),
			EFileDialogFlags::None,
			OutFilenames);
		if (!bChosen || OutFilenames.IsEmpty()) return;

		TargetPath = FPaths::ConvertRelativePathToFull(OutFilenames[0]);
		bPickedNewFile = true;
	}

	FString ErrorMessage;
	bool bImported = false;
	{
		FScopedTransaction Transaction(LOCTEXT("ImportExternalJsonTransaction", "从外部 JSON 导入并烘焙气候"));
		bImported = UUDSC_ClimateDataImporter::ImportClimateProfileFromJsonFile(Current, TargetPath, ErrorMessage);
		if (bImported && bPickedNewFile)
		{
			FString StoredPath = TargetPath;
			FString ContentRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir());
			if (StoredPath.StartsWith(ContentRoot, ESearchCase::IgnoreCase))
			{
				FPaths::MakePathRelativeTo(StoredPath, *ContentRoot);
			}
			Current->Modify();
			Current->PreEditChange(nullptr);
			Current->ExternalJsonRelativePath = StoredPath;
			Current->PostEditChange();
			Current->MarkPackageDirty();
		}
		else if (!bImported)
		{
			Transaction.Cancel();
		}
	}

	if (bImported)
	{
		const FText SuccessText = FText::Format(
			LOCTEXT("ImportJsonSuccessMsg", "外部 JSON 导入并烘焙成功（共 {0} 天）。"),
			FText::AsNumber(Current->CompiledEntries.Num()));
		if (BakeResultText.IsValid()) BakeResultText->SetText(SuccessText);
		ShowWorkbenchNotification(SuccessText, true);
		RebuildWeatherChips();
		if (Chart.IsValid()) Chart->SetClimate(Current);
		RunSimulation(false);
	}
	else
	{
		const FText FailText = FText::Format(
			LOCTEXT("ImportJsonFailMsg", "外部 JSON 导入失败（原资产数据未受影响）：{0}"),
			FText::FromString(ErrorMessage));
		if (BakeResultText.IsValid()) BakeResultText->SetText(FailText);
		ShowWorkbenchNotification(FailText, false);
	}
}

void SUDSC_Workbench::ShowWorkbenchNotification(const FText& Message, bool bSuccess) const
{
	if (!FSlateApplication::IsInitialized()) return;
	FNotificationInfo Info(Message);
	Info.ExpireDuration = bSuccess ? 4.0f : 6.5f;
	Info.bFireAndForget = true;
	Info.bUseSuccessFailIcons = true;
	if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
	{
		Item->SetCompletionState(bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
	}
}

// ================================================================================================
// 日历页
// ================================================================================================

TSharedRef<SWidget> SUDSC_Workbench::BuildCalendarPage()
{
	UUDSC_CalendarConfigAsset* Asset = Calendar.Get();
	if (!Asset) return BuildMessagePage(LOCTEXT("NoCalendar", "请先在顶部“日历”里选择一个资产。"));

	TSharedRef<SVerticalBox> Page = SNew(SVerticalBox);
	Page->AddSlot().AutoHeight()[ MakeSectionTitle(LOCTEXT("CalendarModeTitle", "日历模式")) ];
	Page->AddSlot().AutoHeight()
	[
		SNew(SUDSC_ParamPanel).Owner(Asset).Struct(UUDSC_CalendarConfigAsset::StaticClass()).Container(Asset)
		.OnChanged(FSimpleDelegate::CreateSP(this, &SUDSC_Workbench::RebuildCalendarGrid))
	];
	Page->AddSlot().AutoHeight()[ MakeSectionTitle(LOCTEXT("CalendarRulesTitle", "按月规则与自定义序列")) ];
	Page->AddSlot().AutoHeight()
	[
		MakeFilteredDetails(
			Asset,
			{ GET_MEMBER_NAME_CHECKED(UUDSC_CalendarConfigAsset, MonthRules), GET_MEMBER_NAME_CHECKED(UUDSC_CalendarConfigAsset, CustomSequence) },
			360.0f,
			FSimpleDelegate::CreateSP(this, &SUDSC_Workbench::RebuildCalendarGrid))
	];

	Page->AddSlot().AutoHeight()[ MakeSectionTitle(LOCTEXT("CalendarPreviewTitle", "月历预览")) ];
	Page->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)[ SNew(STextBlock).Text(LOCTEXT("Year", "年")) ]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(80.0f)
			[
				SNew(SSpinBox<int32>).MinValue(1).MaxValue(9999).Delta(1)
				.Value_Lambda([this]() { return CalendarYear; })
				.OnValueChanged_Lambda([this](int32 V) { CalendarYear = V; RebuildCalendarGrid(); })
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(14.0f, 0.0f, 6.0f, 0.0f)[ SNew(STextBlock).Text(LOCTEXT("Month", "月")) ]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(60.0f)
			[
				SNew(SSpinBox<int32>).MinValue(1).MaxValue(12).Delta(1)
				.Value_Lambda([this]() { return CalendarMonth; })
				.OnValueChanged_Lambda([this](int32 V) { CalendarMonth = V; RebuildCalendarGrid(); })
			]
		]
	];
	Page->AddSlot().AutoHeight()[ SAssignNew(CalendarGridBox, SBox) ];
	RebuildCalendarGrid();

	return WrapPage(LOCTEXT("CalendarTitle", "日历"),
		LOCTEXT("CalendarDesc", "选好日历模式后，下面的月历会立刻显示哪些日子存在（绿）、哪些是事件日（橙）、哪些被跳过（灰）。"),
		Page);
}

void SUDSC_Workbench::RebuildCalendarGrid()
{
	if (!CalendarGridBox.IsValid()) return;
	const UUDSC_CalendarConfigAsset* Asset = Calendar.Get();
	if (!Asset)
	{
		CalendarGridBox->SetContent(SNullWidget::NullWidget);
		return;
	}

	TMap<int32, FUDSC_CalendarDate> Scheduled;
	for (const FUDSC_CalendarDate& Date : Asset->BuildMonthSchedule(CalendarYear, CalendarMonth))
	{
		if (Date.Month == CalendarMonth) Scheduled.Add(Date.Day, Date);
	}

	const int32 DaysInMonth = FMath::Max(Asset->GetDaysInMonth(CalendarYear, CalendarMonth), 1);
	TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(2.0f));
	int32 EventCount = 0;
	for (int32 Day = 1; Day <= DaysInMonth; ++Day)
	{
		const FUDSC_CalendarDate* Entry = Scheduled.Find(Day);
		const bool bIsEvent = Entry && (Entry->bFixedEvent || !Entry->EventId.IsNone());
		if (bIsEvent) ++EventCount;
		const FLinearColor Color = bIsEvent ? FLinearColor(0.75f, 0.5f, 0.1f) : (Entry ? FLinearColor(0.15f, 0.42f, 0.27f) : FLinearColor(0.13f, 0.13f, 0.15f));

		Grid->AddSlot((Day - 1) % 7, (Day - 1) / 7)
		[
			SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(Color).Padding(FMargin(4.0f, 3.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::AsCultureInvariant(FString::FromInt(Day))).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(Entry ? FLinearColor::White : FLinearColor(0.5f, 0.5f, 0.55f))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::AsCultureInvariant(bIsEvent ? Entry->EventId.ToString() : FString())).Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
				]
			]
		];
	}

	CalendarGridBox->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.Text(FText::AsCultureInvariant(FString::Printf(TEXT("%d 年 %d 月：共 %d 个游戏日（其中事件日 %d 个）"), CalendarYear, CalendarMonth, Scheduled.Num(), EventCount)))
		]
		+ SVerticalBox::Slot().AutoHeight()[ Grid ]);
}

// ================================================================================================
// 顶栏逻辑
// ================================================================================================

void SUDSC_Workbench::OnProfilePicked(const FAssetData& Asset)
{
	Profile = Cast<UUDSC_SkyWeatherProfile>(Asset.GetAsset());
	if (Session.IsValid() && Profile.IsValid())
	{
		Session->ApplyProfile(Profile.Get());
		Session->HardRefresh();
	}
	SelectPage(CurrentPage);
}

void SUDSC_Workbench::OnClimatePicked(const FAssetData& Asset)
{
	Climate = Cast<UUDSC_ClimateProfileAsset>(Asset.GetAsset());
	RebuildAll();
}

void SUDSC_Workbench::OnCalendarPicked(const FAssetData& Asset)
{
	Calendar = Cast<UUDSC_CalendarConfigAsset>(Asset.GetAsset());
	SelectPage(CurrentPage);
}

void SUDSC_Workbench::RebuildWeatherChips()
{
	if (!WeatherChipsBox.IsValid()) return;
	WeatherChipsBox->ClearChildren();

	const UUDSC_ClimateProfileAsset* Asset = Climate.Get();
	if (!Asset || Asset->WeatherPalette.IsEmpty())
	{
		WeatherChipsBox->AddSlot().AutoHeight()
		[
			SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.Text(LOCTEXT("NoWeatherChips", "选择一个气候资产后，这里会出现它的天气快切按钮。"))
		];
		return;
	}

	TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).UseAllottedSize(true);
	for (const FUDSC_WeatherPaletteEntry& Entry : Asset->WeatherPalette)
	{
		const FUDSC_WeatherPaletteEntry EntryCopy = Entry;
		const FText Name = Entry.DisplayName.IsEmpty() ? FText::AsCultureInvariant(Entry.WeatherPresetId.ToString()) : Entry.DisplayName;
		const FText Tip = FText::AsCultureInvariant(FString::Printf(TEXT("族别：%s；UDW 预设：%s"), *UDSC_WorkbenchColors::FamilyLabel(static_cast<uint8>(Entry.Family)).ToString(), Entry.UDWWeatherPreset.IsNull() ? TEXT("未指定（无法预览）") : *Entry.UDWWeatherPreset.GetAssetName()));

		Wrap->AddSlot().Padding(0.0f, 2.0f, 6.0f, 2.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(UDSC_WorkbenchColors::ForFamily(static_cast<uint8>(Entry.Family)))
			.ToolTipText(Tip)
			.IsEnabled(!Entry.UDWWeatherPreset.IsNull())
			.OnClicked_Lambda([this, EntryCopy]() { if (Session.IsValid()) Session->SetWeather(EntryCopy, 3.0f); return FReply::Handled(); })
			[
				SNew(STextBlock).Text(Name).ColorAndOpacity(FLinearColor::Black)
			]
		];
	}
	WeatherChipsBox->AddSlot().AutoHeight()[ Wrap ];
}

void SUDSC_Workbench::SaveAssets()
{
	TArray<UPackage*> Packages;
	if (UObject* Object = Profile.Get()) Packages.AddUnique(Object->GetOutermost());
	if (UObject* Object = Climate.Get()) Packages.AddUnique(Object->GetOutermost());
	if (UObject* Object = Calendar.Get()) Packages.AddUnique(Object->GetOutermost());
	if (Packages.IsEmpty()) return;
	FEditorFileUtils::PromptForCheckoutAndSave(Packages, /*bCheckDirty*/ true, /*bPromptToSave*/ false);
}

void SUDSC_Workbench::ReconnectPreview()
{
	if (!Session.IsValid()) return;
	Session->Begin();
	RefreshStatus();
	if (Profile.IsValid()) Session->ApplyProfile(Profile.Get());
}

void SUDSC_Workbench::RefreshStatus()
{
	UnboundList.Reset();
	UnboundCount = Session.IsValid() ? Session->CountUnbound(UnboundList) : 0;
}

FText SUDSC_Workbench::GetStatusText() const
{
	if (!Session.IsValid()) return FText::GetEmpty();
	const int32 Total = FUDSC_ProfileBindings::GetAll().Num();
	return FText::AsCultureInvariant(FString::Printf(TEXT("UDS：%s   UDW：%s   参数绑定 %d/%d"),
		Session->HasSky() ? TEXT("已连接") : TEXT("未找到"), Session->HasWeather() ? TEXT("已连接") : TEXT("未找到"), FMath::Max(Total - UnboundCount, 0), Total));
}

FSlateColor SUDSC_Workbench::GetStatusColor() const
{
	const bool bGood = Session.IsValid() && Session->HasSky() && Session->HasWeather() && UnboundCount == 0;
	return bGood ? FSlateColor(FLinearColor(0.35f, 0.85f, 0.45f)) : FSlateColor(FLinearColor(0.95f, 0.75f, 0.25f));
}

FText SUDSC_Workbench::GetStatusTooltip() const
{
	if (UnboundList.IsEmpty()) return LOCTEXT("StatusOk", "所有参数都能在关卡里的 UDS / UDW 上找到对应变量。");
	return FText::AsCultureInvariant(FString::Join(UnboundList, TEXT("\n")));
}

// ================================================================================================
// 昼夜播放
// ================================================================================================

void SUDSC_Workbench::SetPlaying(bool bInPlaying)
{
	if (bInPlaying && (!Session.IsValid() || !Session->IsActive() || (GEditor && GEditor->IsPlaySessionInProgress())))
	{
		bInPlaying = false;
	}

	bPlaying = bInPlaying;
	if (bPlaying && !PlayTicker.IsValid())
	{
		PlayTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SUDSC_Workbench::TickPlayback), 0.0f);
	}
	else if (!bPlaying && PlayTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PlayTicker);
		PlayTicker.Reset();
	}
}

bool SUDSC_Workbench::TickPlayback(float DeltaTime)
{
	if (!bPlaying || !Session.IsValid() || !Session->IsActive() || (GEditor && GEditor->IsPlaySessionInProgress()))
	{
		SetPlaying(false);
		return false;
	}
	float Hours = FMath::Fmod(Session->GetTimeHours() + DeltaTime * PlaySpeedHoursPerSecond, 24.0f);
	if (Hours < 0.0f) Hours += 24.0f;
	Session->SetTimeHours(Hours);
	return true;
}

#undef LOCTEXT_NAMESPACE
