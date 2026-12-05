// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

class UUDSC_ClimateProfileAsset;

/** 12 个月的天气概率堆叠柱状图（读取烘焙数据 CompiledEntries）。 */
class SUDSC_ClimateChart : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SUDSC_ClimateChart) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** 换了气候资产或重新烘焙后调用，重新统计。 */
	void SetClimate(UUDSC_ClimateProfileAsset* InClimate);
	void Refresh();

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

	/** 统计结果：每月各天气的平均概率，Weights[月-1][调色板序号]。 */
	const TArray<TArray<float>>& GetMonthlyWeights() const { return MonthlyWeights; }

private:
	TWeakObjectPtr<UUDSC_ClimateProfileAsset> Climate;
	TArray<TArray<float>> MonthlyWeights;
	TArray<FLinearColor> PaletteColors;
	bool bHasData = false;
};

/** 用固定种子模拟若干天天气，画成色条：改了连续性参数再模拟一次，就能直接看到“天气变黏了”。 */
class SUDSC_WeatherSimStrip : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SUDSC_WeatherSimStrip) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** 模拟 Days 天，从 Year-Month-1 起。SeedSalt 决定随机序列。返回是否成功。 */
	bool Simulate(const UUDSC_ClimateProfileAsset* Climate, int32 Year, int32 Month, int32 Days, int32 SeedSalt);

	/** 统计：模拟里天气“切换”的次数（越少越黏）。 */
	int32 GetChangeCount() const { return ChangeCount; }
	int32 GetSlotCount() const { return SlotColors.Num(); }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	TArray<FLinearColor> SlotColors;
	int32 SlotsPerDay = 1;
	int32 SimDays = 0;
	int32 ChangeCount = 0;
};

namespace UDSC_SunMath
{
	/**
	 * 日出日落（NOAA 近似算法）。DayOfYear 从 1 开始。
	 * 返回 false 表示极昼或极夜（当天没有日出日落）。结果为当地时间的小时数（0~24），不含夏令时。
	 */
	bool ComputeSunriseSunset(double LatitudeDeg, double LongitudeDeg, double TimeZoneHours, int32 DayOfYear, double& OutSunriseHours, double& OutSunsetHours);

	FString FormatHours(double Hours);
}
