// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Types/UDSC_CalendarTypes.h"
#include "UDSC_ClimateTypes.generated.h"

/**
 * Strongly-typed weather family classification.
 * Replaces legacy substring matching ("rain", "cloud") with authoritative taxonomy.
 */
UENUM(BlueprintType)
enum class EUDSC_WeatherFamily : uint8
{
	Clear   UMETA(DisplayName="晴朗", ToolTip="晴天、少云。"),
	Cloudy  UMETA(DisplayName="多云阴天", ToolTip="多云、阴天，没有降水。"),
	Fog     UMETA(DisplayName="雾", ToolTip="薄雾、浓雾。"),
	Rain    UMETA(DisplayName="雨", ToolTip="毛毛雨到大雨。"),
	Snow    UMETA(DisplayName="雪", ToolTip="小雪到暴风雪。"),
	Storm   UMETA(DisplayName="雷暴", ToolTip="带雷电的强降水。"),
	Dust    UMETA(DisplayName="沙尘", ToolTip="扬沙、沙尘暴。"),
	Custom  UMETA(DisplayName="自定义", ToolTip="魔法、幻想等自定义天气。")
};

/**
 * Data source type for climate probability distributions.
 */
UENUM(BlueprintType)
enum class EUDSC_ClimateSourceType : uint8
{
	DataTableCSV   UMETA(DisplayName="Excel / 数据表", ToolTip="用 Excel 或 CSV 导入的数据表配置概率。"),
	ExternalJson   UMETA(DisplayName="外部 JSON 文件", ToolTip="运行时读取标准格式的 JSON 文件。"),
	BakedAssetData UMETA(DisplayName="已烘焙数据", ToolTip="使用已烘焙进资产的二进制缓存，加载最快。")
};

/**
 * Granularity of daily weather slots.
 */
UENUM(BlueprintType)
enum class EUDSC_WeatherGranularity : uint8
{
	Daily  = 0 UMETA(DisplayName="每日一次", ToolTip="一天只掷一次天气。"),
	Period = 1 UMETA(DisplayName="分 4 个时段", ToolTip="清晨、上午、下午、夜晚各掷一次。"),
	Hourly = 2 UMETA(DisplayName="每小时一次", ToolTip="一天 24 个时段，每小时掷一次。")
};

/**
 * Palette entry defining a single weather preset supported by the climate profile.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_WeatherPaletteEntry
{
	GENERATED_BODY()

	/** Unique weather preset identifier (e.g. "Clear_Skies", "Rain_Light", "Overcast"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Weather", meta=(DisplayName="天气 ID", ToolTip="天气的唯一标识，例如 Clear_Skies。"))
	FName WeatherPresetId = NAME_None;

	/** Localized display name for UI presentation (HUD, calendar forecast cards). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Weather", meta=(DisplayName="显示名称", ToolTip="天气在 HUD 和日历预报里显示的名字。"))
	FText DisplayName;

	/** Weather family classification for continuity, transitions, and audio/visual grouping. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Weather", meta=(DisplayName="天气族别", ToolTip="决定天气如何衔接，以及雨雪判定。"))
	EUDSC_WeatherFamily Family = EUDSC_WeatherFamily::Clear;

	/** Soft object reference to the corresponding Ultra Dynamic Weather preset asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Weather", meta=(DisplayName="UDW 天气预设", ToolTip="对应的 Ultra Dynamic Weather 预设资产。"))
	TSoftObjectPtr<UObject> UDWWeatherPreset;

	/** If true, this weather triggers outdoor soil auto-watering and player wetness accumulation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Weather", meta=(DisplayName="算作下雨", ToolTip="开启后会给农田浇水，玩家也会被淋湿。"))
	bool bCountsAsRainForGameplay = false;

	bool IsValid() const { return !WeatherPresetId.IsNone(); }

	bool operator==(const FUDSC_WeatherPaletteEntry& Other) const
	{
		return WeatherPresetId == Other.WeatherPresetId
			&& Family == Other.Family
			&& UDWWeatherPreset == Other.UDWWeatherPreset
			&& bCountsAsRainForGameplay == Other.bCountsAsRainForGameplay;
	}

	bool operator!=(const FUDSC_WeatherPaletteEntry& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * Solar and geographic simulation settings for Ultra Dynamic Sky reflection control.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_SolarSimulationSettings
{
	GENERATED_BODY()

	/** Latitude in decimal degrees (-90.0 to +90.0). Default is Paris, France. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Geography", meta=(DisplayName="纬度", ToolTip="所在地纬度，北纬为正。", UDSCUnit="°", ClampMin=-90.0, ClampMax=90.0))
	float Latitude = 48.8566f;

	/** Longitude in decimal degrees (-180.0 to +180.0). Default is Paris, France. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Geography", meta=(DisplayName="经度", ToolTip="所在地经度，东经为正。", UDSCUnit="°", ClampMin=-180.0, ClampMax=180.0))
	float Longitude = 2.3522f;

	/** Time zone offset in hours from UTC (-12.0 to +14.0). Default is CET (+1.0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Geography", meta=(DisplayName="时区", ToolTip="相对 UTC 的小时偏移，如东八区填 8。", UDSCUnit="h", ClampMin=-12.0, ClampMax=14.0))
	float TimeZone = 1.0f;

	/** Enables realistic sun positioning based on date, time, latitude, and longitude. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation", meta=(DisplayName="真实太阳位置", ToolTip="按经纬度、日期推算太阳位置，会接管时间轴。"))
	bool bSimulateRealSun = true;

	/** Enables realistic moon positioning and lunar orbital calculations. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation", meta=(DisplayName="真实月亮位置", ToolTip="按经纬度、日期推算月亮位置与月相。"))
	bool bSimulateRealMoon = false;

	/** Enables realistic starfield rotation based on time and geographical position. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation", meta=(DisplayName="真实星空", ToolTip="按经纬度、日期推算星空朝向。"))
	bool bSimulateRealStars = true;

	/** Enables daylight saving time adjustments. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation", meta=(DisplayName="启用夏令时", ToolTip="按下面的规则在夏季把时钟拨快一小时。"))
	bool bApplyDaylightSavingTime = true;

	/** Month when Daylight Saving Time begins (1~12). EU/Paris default is 3 (March). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation|DST", meta=(DisplayName="夏令时开始月份", ToolTip="夏令时从几月开始。", UDSCAdvanced="true", ClampMin=1, ClampMax=12))
	int32 DaylightSavingStartMonth = 3;

	/** Day of week when DST begins (0=Monday, 6=Sunday). EU/Paris default is 6 (Sunday). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation|DST", meta=(DisplayName="夏令时开始星期", ToolTip="0 为周一，6 为周日。", UDSCAdvanced="true", ClampMin=0, ClampMax=6))
	int32 DaylightSavingStartDayOfWeek = 6;

	/** N-th occurrence of the day of week (0=last occurrence). EU/Paris default is 0 (last Sunday). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation|DST", meta=(DisplayName="夏令时开始第几个", ToolTip="该月第几个这个星期；0 表示最后一个。", UDSCAdvanced="true", ClampMin=0, ClampMax=5))
	int32 DaylightSavingStartDayCount = 0;

	/** Hour when DST starts (0~23). EU/Paris default is 2 (02:00). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation|DST", meta=(DisplayName="夏令时开始小时", ToolTip="几点开始拨快，0 到 23。", UDSCAdvanced="true", ClampMin=0, ClampMax=23))
	int32 DaylightSavingStartHour = 2;

	/** Month when Daylight Saving Time ends (1~12). EU/Paris default is 10 (October). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation|DST", meta=(DisplayName="夏令时结束月份", ToolTip="夏令时到几月结束。", UDSCAdvanced="true", ClampMin=1, ClampMax=12))
	int32 DaylightSavingEndMonth = 10;

	/** Day of week when DST ends (0=Monday, 6=Sunday). EU/Paris default is 6 (Sunday). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation|DST", meta=(DisplayName="夏令时结束星期", ToolTip="0 为周一，6 为周日。", UDSCAdvanced="true", ClampMin=0, ClampMax=6))
	int32 DaylightSavingEndDayOfWeek = 6;

	/** N-th occurrence of the day of week (0=last occurrence). EU/Paris default is 0 (last Sunday). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation|DST", meta=(DisplayName="夏令时结束第几个", ToolTip="该月第几个这个星期；0 表示最后一个。", UDSCAdvanced="true", ClampMin=0, ClampMax=5))
	int32 DaylightSavingEndDayCount = 0;

	/** Hour when DST ends (0~23). EU/Paris default is 3 (03:00). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation|DST", meta=(DisplayName="夏令时结束小时", ToolTip="几点拨回，0 到 23。", UDSCAdvanced="true", ClampMin=0, ClampMax=23))
	int32 DaylightSavingEndHour = 3;

	/** Compensates fog horizon on flat UE landscape for realistic sun visual alignment. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Solar Simulation", meta=(DisplayName="补偿平坦地平线雾", ToolTip="修正平坦地形上太阳与雾地平线的视觉偏差。", UDSCAdvanced="true"))
	bool bCompensateSimulationForFlatFogHorizon = true;
};

/**
 * Markov chain weather continuity rules.
 * Controls persistence duration, transition bridging, and abrupt change chances.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_WeatherContinuityRules
{
	GENERATED_BODY()

	/** Master toggle for Markov continuity. When false, rolls independently every slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="天气连续性", ToolTip="开启后天气会成段持续，而不是每个时段独立乱跳。"))
	bool bEnableWeatherContinuity = true;

	/** Minimum consecutive slots dry/cloudy/foggy weather must persist before changing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="晴阴最短持续时段", ToolTip="晴、阴、雾至少连续几个时段才允许切换。", UIMax=12, ClampMin=1))
	int32 DryMinSlots = 4;

	/** Minimum consecutive slots precipitation (rain/snow) must persist before changing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="降水最短持续时段", ToolTip="下雨、下雪至少连续几个时段才允许停。", UIMax=12, ClampMin=1))
	int32 PrecipitationMinSlots = 4;

	/** Slot count beyond which persistence multipliers gradually attenuate back to base weights. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="惯性衰减时段", ToolTip="持续超过这么多时段后，惯性逐渐消失。", UIMax=48, UDSCAdvanced="true", ClampMin=1))
	int32 SoftMaxSlots = 12;

	/** Multiplier boosting current weather persistence for non-precipitation weather. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="天气惯性倍率", ToolTip="越大越倾向于维持当前的晴阴雾天气。", UIMax=20, ClampMin=1.0))
	float StayWeightMultiplier = 6.0f;

	/** Multiplier boosting current weather persistence for rain and snow weather. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="降水惯性倍率", ToolTip="越大雨雪下得越久。", UIMax=30, ClampMin=1.0))
	float PrecipitationStayWeightMultiplier = 10.0f;

	/** Multiplier boosting alternative weathers in the exact same weather family. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="同族偏好倍率", ToolTip="越大越倾向于换成同一族别的天气。", UIMax=10, UDSCAdvanced="true", ClampMin=1.0))
	float FamilyWeightMultiplier = 3.0f;

	/** Chance (0.0~1.0) that a slot roll ignores continuity damping for an abrupt weather front. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="突变概率", ToolTip="每个时段无视惯性突然变天的概率。", UDSCAdvanced="true", ClampMin=0.0, ClampMax=1.0))
	float AbruptChangeChance = 0.015f;

	/** If true, transitions between Clear and Rain/Snow must pass through Cloudy/Fog intermediate slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="降水需云层过渡", ToolTip="从晴天到下雨必须先经过多云或雾。"))
	bool bRequireCloudTransitionForPrecipitation = true;

	/** Multiplier boosting cloudy/overcast/foggy bridge choices during cloud transitions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Continuity", meta=(DisplayName="云层过渡倍率", ToolTip="越大越容易用多云、雾来衔接晴雨变化。", UIMax=20, UDSCAdvanced="true", ClampMin=1.0))
	float CloudBridgeWeightMultiplier = 6.0f;
};

/**
 * Standard DataTable row for CSV/Excel climate probability configuration (Mode A).
 * Hierarchical matching priority: (M, D, S) > (M, D, -1) > (M, 0, -1) > (0, 0, -1).
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_ClimateProbabilityRow : public FTableRowBase
{
	GENERATED_BODY()

	/** Month (1~12). 0 represents all months (wildcard). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Climate", meta=(ClampMin=0, ClampMax=12))
	int32 Month = 1;

	/** Day (1~31). 0 represents all days of the month (wildcard). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Climate", meta=(ClampMin=0, ClampMax=31))
	int32 Day = 0;

	/** TimeSlot (-1 for full-day wildcard; 0~23 for Hourly; 0~3 for Period). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Climate", meta=(ClampMin=-1, ClampMax=23))
	int32 TimeSlot = -1;

	/** Expected Celsius temperature range (X = Min, Y = Max). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Climate")
	FVector2D TemperatureRangeCelsius = FVector2D(10.0f, 22.0f);

	/** Expected relative humidity percentage range (X = Min, Y = Max). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Climate")
	FVector2D HumidityRangePercent = FVector2D(50.0f, 75.0f);

	/** Relative weights per WeatherPresetId. Values are normalized automatically during bake/roll. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Climate")
	TMap<FName, float> WeatherWeights;
};

/**
 * Compact baked climate slot for fast runtime evaluation (Mode C).
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_CompiledClimateSlot
{
	GENERATED_BODY()

	/** Slot index within the day (0~23 for hourly, 0~3 for period, 0 for daily). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate")
	int32 SlotIndex = 0;

	/** Expected Celsius temperature range (X = Min, Y = Max). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate")
	FVector2D TemperatureRangeCelsius = FVector2D(10.0f, 22.0f);

	/** Expected relative humidity range (X = Min, Y = Max). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate")
	FVector2D HumidityRangePercent = FVector2D(50.0f, 75.0f);

	/** Pre-normalized weights aligned 1:1 with parent asset's WeatherPalette. Sums to 1.0. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate")
	TArray<float> NormalizedWeights;

	int32 PickWeatherIndex(float Roll0To1) const;
	bool IsValid(int32 ExpectedPaletteCount) const;
};

/**
 * Compact baked daily climate entry packaged directly in the climate profile asset.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_CompiledClimateDayEntry
{
	GENERATED_BODY()

	/** Month (1~12). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate", meta=(ClampMin=1, ClampMax=12))
	int32 Month = 1;

	/** Day of month (1~31). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate", meta=(ClampMin=1, ClampMax=31))
	int32 Day = 1;

	/** Number of historical sample years supporting this distribution. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate", meta=(ClampMin=0))
	int32 SampleYears = 30;

	/** Expected Celsius temperature range for the entire day (X = Min, Y = Max). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate")
	FVector2D TemperatureRangeCelsius = FVector2D(10.0f, 22.0f);

	/** Expected relative humidity percentage range for the entire day (X = Min, Y = Max). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate")
	FVector2D HumidityRangePercent = FVector2D(50.0f, 75.0f);

	/** Baked climate slots for this day. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Climate")
	TArray<FUDSC_CompiledClimateSlot> Slots;

	const FUDSC_CompiledClimateSlot* FindSlot(int32 SlotIndex) const;
	bool ComputeDayAverageWeights(int32 PaletteCount, TArray<float>& OutAverageWeights) const;
	bool ComputeSlotRangeAverage(
		int32 MinSlotIndex,
		int32 MaxSlotIndex,
		int32 PaletteCount,
		TArray<float>& OutAverageWeights,
		FVector2D& OutTempMinMax,
		FVector2D& OutHumidityMinMax) const;
	void GetTemperatureAndHumidityExtremes(FVector2D& OutTempMinMax, FVector2D& OutHumidityMinMax) const;
};

/**
 * Shared localized display name, short glyph, and accent color lookup table for standard weather presets.
 */
struct UDSCONTROLLER_API FUDSC_WeatherDisplayInfo
{
	static FText GetDefaultDisplayName(FName WeatherPresetId);
	static FText GetShortGlyph(FName WeatherPresetId, EUDSC_WeatherFamily Family);
	static FLinearColor GetAccentColor(FName WeatherPresetId, EUDSC_WeatherFamily Family);
};

/**
 * Daily weather forecast summary for UI display (Calendar Forecast Widget, World Actor).
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_WeatherForecastSummary
{
	GENERATED_BODY()

	/** Calendar date being forecasted. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast")
	FUDSC_CalendarDate Date;

	/** Primary / dominant forecasted weather preset ID. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast")
	FName PrimaryWeatherPresetId = NAME_None;

	/** Localized summary text (e.g. "Clear", "Overcast with rain"). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast")
	FText WeatherSummary;

	/** Forecasted minimum temperature in Celsius. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast")
	float MinTemperatureCelsius = 0.0f;

	/** Forecasted maximum temperature in Celsius. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast")
	float MaxTemperatureCelsius = 0.0f;

	/** Forecasted minimum relative humidity percentage. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast", meta=(ClampMin=0, ClampMax=100))
	int32 MinHumidityPercent = 0;

	/** Forecasted maximum relative humidity percentage. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast", meta=(ClampMin=0, ClampMax=100))
	int32 MaxHumidityPercent = 0;

	/** True if the forecasted weather triggers outdoor farming auto-watering. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast")
	bool bCountsAsRain = false;

	/** Estimated precipitation probability for the date (0.0 to 1.0). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast", meta=(ClampMin=0.0, ClampMax=1.0))
	float PrecipitationTendency = 0.0f;

	/** Historical sample years supporting this forecast. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast")
	int32 HistoricalSampleYears = 0;

	/** True if this summary represents the active current town date. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forecast")
	bool bCurrentTownDate = false;

	bool IsValid() const { return Date.IsValid() && !PrimaryWeatherPresetId.IsNone(); }
};
