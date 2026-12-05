// Copyright @Cooker Dev

#include "Workbench/SUDSC_ClimateViews.h"

#include "Data/UDSC_ClimateProfileAsset.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Workbench/UDSC_WorkbenchCommon.h"

#define LOCTEXT_NAMESPACE "SUDSC_ClimateViews"

namespace
{
	void DrawRect(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry, const FVector2f& Pos, const FVector2f& Size, const FLinearColor& Color)
	{
		FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), FAppStyle::GetBrush(TEXT("WhiteBrush")), ESlateDrawEffect::None, Color);
	}

	void DrawLabel(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry, const FVector2f& Pos, const FString& Text, const FLinearColor& Color)
	{
		const FSlateFontInfo Font = FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont"));
		FSlateDrawElement::MakeText(Elements, Layer, Geometry.ToPaintGeometry(FVector2f(80.0f, 16.0f), FSlateLayoutTransform(Pos)), Text, Font, ESlateDrawEffect::None, Color);
	}
}

// ================================================================================================
// SUDSC_ClimateChart
// ================================================================================================

void SUDSC_ClimateChart::Construct(const FArguments& InArgs)
{
}

void SUDSC_ClimateChart::SetClimate(UUDSC_ClimateProfileAsset* InClimate)
{
	Climate = InClimate;
	Refresh();
}

void SUDSC_ClimateChart::Refresh()
{
	MonthlyWeights.Reset();
	PaletteColors.Reset();
	bHasData = false;

	const UUDSC_ClimateProfileAsset* Asset = Climate.Get();
	if (!Asset || Asset->WeatherPalette.IsEmpty() || !Asset->HasCompiledData()) return;

	const int32 PaletteCount = Asset->WeatherPalette.Num();
	TMap<uint8, int32> FamilyRank;
	for (const FUDSC_WeatherPaletteEntry& Entry : Asset->WeatherPalette)
	{
		const uint8 Family = static_cast<uint8>(Entry.Family);
		const int32 Rank = FamilyRank.FindOrAdd(Family)++;
		FLinearColor Color = UDSC_WorkbenchColors::ForFamily(Family);
		const float Shade = FMath::Max(1.0f - 0.18f * Rank, 0.4f);
		PaletteColors.Add(FLinearColor(Color.R * Shade, Color.G * Shade, Color.B * Shade, 1.0f));
	}

	MonthlyWeights.SetNum(12);
	TArray<int32> DaysPerMonth;
	DaysPerMonth.Init(0, 12);
	for (TArray<float>& Month : MonthlyWeights) Month.Init(0.0f, PaletteCount);

	for (const FUDSC_CompiledClimateDayEntry& Day : Asset->CompiledEntries)
	{
		if (Day.Month < 1 || Day.Month > 12) continue;
		TArray<float> DayWeights;
		if (!Day.ComputeDayAverageWeights(PaletteCount, DayWeights) || DayWeights.Num() != PaletteCount) continue;
		TArray<float>& Month = MonthlyWeights[Day.Month - 1];
		for (int32 i = 0; i < PaletteCount; ++i) Month[i] += DayWeights[i];
		++DaysPerMonth[Day.Month - 1];
	}

	for (int32 m = 0; m < 12; ++m)
	{
		if (DaysPerMonth[m] <= 0) continue;
		float Sum = 0.0f;
		for (float& W : MonthlyWeights[m]) { W /= DaysPerMonth[m]; Sum += W; }
		if (Sum > KINDA_SMALL_NUMBER) for (float& W : MonthlyWeights[m]) W /= Sum;
		bHasData = true;
	}
	Invalidate(EInvalidateWidgetReason::Paint);
}

FVector2D SUDSC_ClimateChart::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D(420.0, 170.0);
}

int32 SUDSC_ClimateChart::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	if (Size.X <= 0.5f || Size.Y <= 0.5f) return LayerId;
	DrawRect(OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size, FLinearColor(0.05f, 0.05f, 0.06f, 1.0f));

	if (!bHasData)
	{
		DrawLabel(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2f(12.0f, FMath::Max(Size.Y * 0.5f - 8.0f, 2.0f)), LOCTEXT("NoClimateData", "尚未烘焙气候数据：先导入 JSON 或烘焙数据表").ToString(), FLinearColor(0.7f, 0.7f, 0.75f));
		return LayerId + 1;
	}

	const float Left = 8.0f, Right = 8.0f, Top = 8.0f, Bottom = 20.0f;
	const float AreaW = Size.X - Left - Right;
	const float AreaH = Size.Y - Top - Bottom;
	if (AreaW <= 1.0f || AreaH <= 1.0f) return LayerId + 1;

	const float Slot = AreaW / 12.0f;
	const float BarW = FMath::Max(Slot * 0.7f, 1.0f);

	for (int32 m = 0; m < 12; ++m)
	{
		float YCursor = Top + AreaH;
		const float X = Left + Slot * m + (Slot - BarW) * 0.5f;
		for (int32 i = 0; i < MonthlyWeights[m].Num(); ++i)
		{
			const float H = MonthlyWeights[m][i] * AreaH;
			if (H < 0.5f) continue;
			YCursor -= H;
			DrawRect(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2f(X, YCursor), FVector2f(BarW, H), PaletteColors.IsValidIndex(i) ? PaletteColors[i] : FLinearColor::White);
		}
		DrawLabel(OutDrawElements, LayerId + 2, AllottedGeometry, FVector2f(FMath::Max(X + BarW * 0.5f - 6.0f, 0.0f), Top + AreaH + 3.0f), FText::Format(LOCTEXT("MonthFmt", "{0}月"), FText::AsNumber(m + 1)).ToString(), FLinearColor(0.8f, 0.8f, 0.85f));
	}
	return LayerId + 2;
}

// ================================================================================================
// SUDSC_WeatherSimStrip
// ================================================================================================

void SUDSC_WeatherSimStrip::Construct(const FArguments& InArgs)
{
}

FVector2D SUDSC_WeatherSimStrip::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D(420.0, 44.0);
}

bool SUDSC_WeatherSimStrip::Simulate(const UUDSC_ClimateProfileAsset* Climate, int32 Year, int32 Month, int32 Days, int32 SeedSalt)
{
	SlotColors.Reset();
	ChangeCount = 0;
	SimDays = 0;
	if (!Climate || Climate->WeatherPalette.IsEmpty() || Days <= 0)
	{
		Invalidate(EInvalidateWidgetReason::Paint);
		return false;
	}

	SlotsPerDay = Climate->Granularity == EUDSC_WeatherGranularity::Hourly ? 24 : (Climate->Granularity == EUDSC_WeatherGranularity::Period ? 4 : 1);
	FName Current = NAME_None;
	int32 Consecutive = 0;
	const FDateTime Start(FMath::Clamp(Year, 1, 9999), FMath::Clamp(Month, 1, 12), 1);

	for (int32 DayOffset = 0; DayOffset < Days; ++DayOffset)
	{
		const FDateTime Date = Start + FTimespan::FromDays(DayOffset);
		for (int32 Slot = 0; Slot < SlotsPerDay; ++Slot)
		{
			FName OutId = NAME_None;
			float Temp = 0.0f, Humidity = 0.0f;
			if (!UUDSC_WeatherProbabilityEngine::EvaluateWeather(Climate, Date.GetYear(), Date.GetMonth(), Date.GetDay(), Slot, SeedSalt, Current, Consecutive, false, OutId, Temp, Humidity))
			{
				SlotColors.Add(FLinearColor(0.2f, 0.2f, 0.2f));
				continue;
			}
			if (OutId == Current) ++Consecutive;
			else
			{
				if (!Current.IsNone()) ++ChangeCount;
				Current = OutId;
				Consecutive = 1;
			}
			SlotColors.Add(UDSC_WorkbenchColors::ForFamily(static_cast<uint8>(Climate->FindFamily(OutId))));
		}
	}
	SimDays = Days;
	Invalidate(EInvalidateWidgetReason::Paint);
	return SlotColors.Num() > 0;
}

int32 SUDSC_WeatherSimStrip::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	if (Size.X <= 0.5f || Size.Y <= 0.5f) return LayerId;
	DrawRect(OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size, FLinearColor(0.05f, 0.05f, 0.06f, 1.0f));

	if (SlotColors.IsEmpty())
	{
		DrawLabel(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2f(10.0f, FMath::Max(Size.Y * 0.5f - 8.0f, 2.0f)), LOCTEXT("NoSimData", "点“模拟”查看一段时间内的天气走势").ToString(), FLinearColor(0.7f, 0.7f, 0.75f));
		return LayerId + 1;
	}

	const float StripH = Size.Y - 16.0f;
	if (StripH <= 1.0f) return LayerId + 1;

	// 合并相邻同色槽位为单次 DrawRect，降低 720 槽逐格绘制开销。
	const float CellW = Size.X / static_cast<float>(SlotColors.Num());
	int32 RunStart = 0;
	while (RunStart < SlotColors.Num())
	{
		const FLinearColor& RunColor = SlotColors[RunStart];
		int32 RunEnd = RunStart + 1;
		while (RunEnd < SlotColors.Num() && SlotColors[RunEnd] == RunColor)
		{
			++RunEnd;
		}
		const float X0 = CellW * static_cast<float>(RunStart);
		const float X1 = CellW * static_cast<float>(RunEnd);
		DrawRect(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2f(X0, 0.0f), FVector2f(FMath::Max(X1 - X0, 1.0f), StripH), RunColor);
		RunStart = RunEnd;
	}

	// 天数刻度
	const float DayW = Size.X / static_cast<float>(FMath::Max(SimDays, 1));
	for (int32 d = 0; d < SimDays; d += 5)
	{
		DrawRect(OutDrawElements, LayerId + 2, AllottedGeometry, FVector2f(DayW * d, StripH), FVector2f(1.0f, 4.0f), FLinearColor(0.8f, 0.8f, 0.85f));
		DrawLabel(OutDrawElements, LayerId + 2, AllottedGeometry, FVector2f(DayW * d + 2.0f, StripH + 2.0f), FText::Format(LOCTEXT("DayFmt", "第{0}天"), FText::AsNumber(d + 1)).ToString(), FLinearColor(0.75f, 0.75f, 0.8f));
	}
	return LayerId + 2;
}

// ================================================================================================
// Sun math
// ================================================================================================

bool UDSC_SunMath::ComputeSunriseSunset(double LatitudeDeg, double LongitudeDeg, double TimeZoneHours, int32 DayOfYear, double& OutSunriseHours, double& OutSunsetHours)
{
	if (!FMath::IsFinite(LatitudeDeg) || !FMath::IsFinite(LongitudeDeg) || !FMath::IsFinite(TimeZoneHours)) return false;
	if (FMath::Abs(LatitudeDeg) >= 89.999) return false;

	const int32 ClampedDay = FMath::Clamp(DayOfYear, 1, 366);
	const double Gamma = 2.0 * PI / 365.0 * (ClampedDay - 1);
	const double EqTime = 229.18 * (0.000075 + 0.001868 * FMath::Cos(Gamma) - 0.032077 * FMath::Sin(Gamma) - 0.014615 * FMath::Cos(2.0 * Gamma) - 0.040849 * FMath::Sin(2.0 * Gamma));
	const double Decl = 0.006918 - 0.399912 * FMath::Cos(Gamma) + 0.070257 * FMath::Sin(Gamma) - 0.006758 * FMath::Cos(2.0 * Gamma) + 0.000907 * FMath::Sin(2.0 * Gamma) - 0.002697 * FMath::Cos(3.0 * Gamma) + 0.00148 * FMath::Sin(3.0 * Gamma);

	const double LatRad = FMath::DegreesToRadians(LatitudeDeg);
	const double Denom = FMath::Cos(LatRad) * FMath::Cos(Decl);
	if (!FMath::IsFinite(Denom) || FMath::Abs(Denom) < 1e-8) return false;

	const double CosHa = FMath::Cos(FMath::DegreesToRadians(90.833)) / Denom - FMath::Tan(LatRad) * FMath::Tan(Decl);
	if (!FMath::IsFinite(CosHa) || CosHa < -1.0 || CosHa > 1.0) return false;

	const double HaDeg = FMath::RadiansToDegrees(FMath::Acos(CosHa));
	const double SunriseUtcMin = 720.0 - 4.0 * (LongitudeDeg + HaDeg) - EqTime;
	const double SunsetUtcMin = 720.0 - 4.0 * (LongitudeDeg - HaDeg) - EqTime;

	auto Wrap24 = [](double Hours) -> double
	{
		const double Mod = FMath::Fmod(Hours, 24.0);
		return Mod < 0.0 ? Mod + 24.0 : Mod;
	};
	OutSunriseHours = Wrap24(SunriseUtcMin / 60.0 + TimeZoneHours);
	OutSunsetHours = Wrap24(SunsetUtcMin / 60.0 + TimeZoneHours);
	return FMath::IsFinite(OutSunriseHours) && FMath::IsFinite(OutSunsetHours);
}

FString UDSC_SunMath::FormatHours(double Hours)
{
	if (!FMath::IsFinite(Hours)) return TEXT("--:--");
	constexpr int32 MinutesPerDay = 24 * 60;
	int32 TotalMinutes = FMath::RoundToInt(Hours * 60.0) % MinutesPerDay;
	if (TotalMinutes < 0) TotalMinutes += MinutesPerDay;
	return FString::Printf(TEXT("%02d:%02d"), TotalMinutes / 60, TotalMinutes % 60);
}

#undef LOCTEXT_NAMESPACE
