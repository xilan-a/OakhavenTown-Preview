// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Widgets/SCompoundWidget.h"
#include "Workbench/UDSC_WorkbenchCommon.h"

class FUDSC_PreviewSession;
class FUDSC_ViewportFocus;
class SBox;
class SUDSC_ClimateChart;
class SUDSC_WeatherSimStrip;
class SVerticalBox;
class UObject;
class UUDSC_CalendarConfigAsset;
class UUDSC_ClimateProfileAsset;
class UUDSC_SkyWeatherProfile;
struct FAssetData;
struct FUDSC_WeatherPaletteEntry;

/**
 * UDSC 环境工作台：左侧按“我想调什么”分页，右侧是自动生成的参数面板；
 * 顶部有时间刷和天气快切。拖动参数时关卡视口自动转向对应机位，松手回位。
 */
class SUDSC_Workbench : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUDSC_Workbench) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SUDSC_Workbench() override;

	/** 从资产双击打开时，把该资产设为当前编辑对象。 */
	void FocusAsset(UObject* Asset);

	void SelectPageForTests(int32 Page) { SelectPage(Page); }
	static constexpr int32 GetPageCount() { return PageCount; }

#if WITH_DEV_AUTOMATION_TESTS
	bool IsPlayingForTests() const { return bPlaying; }
	void SetPlayingForTests(bool bInPlaying) { SetPlaying(bInPlaying); }
	bool TickPlaybackForTests(float DeltaTime) { return TickPlayback(DeltaTime); }
	TSharedPtr<FUDSC_PreviewSession> GetSessionForTests() const { return Session; }
#endif

private:
	enum EPage : int32
	{
		PagePresets = 0,
		PageClouds,
		PageCelestial,
		PageAtmosphere,
		PageSurface,
		PageClimate,
		PageCalendar,
		PageCount
	};

	// ---- 结构 ----
	TSharedRef<SWidget> BuildTopBar();
	TSharedRef<SWidget> BuildTimeBar();
	TSharedRef<SWidget> BuildNav();
	TSharedRef<SWidget> BuildPage(int32 Page);
	void SelectPage(int32 Page);
	void RebuildAll();

	// ---- 页面 ----
	TSharedRef<SWidget> WrapPage(const FText& Title, const FText& Description, TSharedRef<SWidget> Content);
	TSharedRef<SWidget> BuildMessagePage(const FText& Message);
	TSharedRef<SWidget> BuildPresetsPage();
	TSharedRef<SWidget> BuildSkyPanelPage(int32 Page);
	TSharedRef<SWidget> BuildClimatePage();
	TSharedRef<SWidget> BuildCalendarPage();
	TSharedRef<SWidget> MakeSectionTitle(const FText& Title);
	TSharedRef<SWidget> MakeFilteredDetails(UObject* Object, const TArray<FName>& VisibleNames, float MaxHeight, FSimpleDelegate OnChanged = FSimpleDelegate());

	// ---- 交互 ----
	void HandleSkyParamChanged();
	void HandleClimatePaletteChanged();
	void HandleClimateRulesChanged();
	void HandleSessionRestored();
	void HandleSessionEnded();
	void HandlePostUndoRedo();
	void HandleDragBegin(EUDSC_Focus Focus);
	void HandleDragEnd();
	void OnProfilePicked(const FAssetData& Asset);
	void OnClimatePicked(const FAssetData& Asset);
	void OnCalendarPicked(const FAssetData& Asset);
	void ApplyPreset(const FAssetData& PresetAsset);
	void ApplyCity(const FString& CityName);
	void ImportExternalJson(bool bForcePickFile);
	void ShowWorkbenchNotification(const FText& Message, bool bSuccess) const;
	void RebuildWeatherChips();
	void RebuildCalendarGrid();
	void RunSimulation(bool bNewSeed);
	void SaveAssets();
	void ReconnectPreview();
	void RefreshStatus();
	void SetPlaying(bool bInPlaying);
	bool TickPlayback(float DeltaTime);

	FText GetStatusText() const;
	FSlateColor GetStatusColor() const;
	FText GetStatusTooltip() const;

	// ---- 数据 ----
	TWeakObjectPtr<UUDSC_SkyWeatherProfile> Profile;
	TWeakObjectPtr<UUDSC_ClimateProfileAsset> Climate;
	TWeakObjectPtr<UUDSC_CalendarConfigAsset> Calendar;

	TSharedPtr<FUDSC_PreviewSession> Session;
	TSharedPtr<FUDSC_ViewportFocus> ViewportFocus;

	int32 CurrentPage = PagePresets;
	TSharedPtr<SBox> ContentBox;
	TSharedPtr<SVerticalBox> WeatherChipsBox;
	TSharedPtr<SBox> CalendarGridBox;
	TSharedPtr<SUDSC_ClimateChart> Chart;
	TSharedPtr<SUDSC_WeatherSimStrip> SimStrip;
	TSharedPtr<class STextBlock> SimStatsText;
	TSharedPtr<class STextBlock> BakeResultText;
	TArray<TSharedPtr<FString>> CityOptions;

	int32 UnboundCount = 0;
	TArray<FString> UnboundList;

	bool bPlaying = false;
	float PlaySpeedHoursPerSecond = 1.5f;
	FTSTicker::FDelegateHandle PlayTicker;
	FDelegateHandle SessionRestoredHandle;
	FDelegateHandle SessionEndedHandle;
	FDelegateHandle PostUndoRedoHandle;

	int32 CalendarYear = 2026;
	int32 CalendarMonth = 1;
	int32 SimMonth = 6;
	int32 SimSeed = 12345;
	bool bIsBuildingPage = false;
};
