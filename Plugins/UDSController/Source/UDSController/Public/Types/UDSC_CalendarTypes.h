// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "UDSC_CalendarTypes.generated.h"

UENUM(BlueprintType)
enum class EUDSC_CalendarMode : uint8
{
	ContinuousGregorian UMETA(DisplayName="连续公历", ToolTip="每天都有，按真实月份天数（含闰年）从 1 号过到月底。"),
	FixedDaysPerMonth   UMETA(DisplayName="固定月长", ToolTip="每个月固定天数，例如每月 28 天。"),
	SparseEventDriven   UMETA(DisplayName="稀疏事件", ToolTip="每月只有随机日和固定事件日，其余日期跳过。"),
	CustomDateSequence  UMETA(DisplayName="自定义序列", ToolTip="按手写的日期列表依次推进。")
};

USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_CalendarDate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="Calendar", meta=(DisplayName="年"))
	int32 Year = 2026;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="Calendar", meta=(DisplayName="月", ClampMin=1, ClampMax=12))
	int32 Month = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="Calendar", meta=(DisplayName="日", ClampMin=1, ClampMax=31))
	int32 Day = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="Calendar",
		meta=(DisplayName="本月第几个游戏日", ToolTip="稀疏事件模式下，这是本月排期里的第几个游戏日。", UDSCAdvanced="true"))
	int32 MonthSequenceIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="Calendar",
		meta=(DisplayName="事件 ID", ToolTip="这一天关联的事件，没有则留空。"))
	FName EventId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="Calendar",
		meta=(DisplayName="固定事件日", ToolTip="这一天是否为固定事件日。"))
	bool bFixedEvent = false;

	bool operator==(const FUDSC_CalendarDate& Other) const
	{
		return Year == Other.Year
			&& Month == Other.Month
			&& Day == Other.Day
			&& MonthSequenceIndex == Other.MonthSequenceIndex
			&& EventId == Other.EventId
			&& bFixedEvent == Other.bFixedEvent;
	}

	bool operator!=(const FUDSC_CalendarDate& Other) const
	{
		return !(*this == Other);
	}

	bool operator<(const FUDSC_CalendarDate& Other) const
	{
		if (Year != Other.Year) return Year < Other.Year;
		if (Month != Other.Month) return Month < Other.Month;
		if (Day != Other.Day) return Day < Other.Day;
		if (MonthSequenceIndex != Other.MonthSequenceIndex) return MonthSequenceIndex < Other.MonthSequenceIndex;
		if (bFixedEvent != Other.bFixedEvent) return !bFixedEvent && Other.bFixedEvent;
		return EventId.Compare(Other.EventId) < 0;
	}

	friend uint32 GetTypeHash(const FUDSC_CalendarDate& Date)
	{
		uint32 Hash = HashCombine(GetTypeHash(Date.Year), GetTypeHash(Date.Month));
		Hash = HashCombine(Hash, GetTypeHash(Date.Day));
		Hash = HashCombine(Hash, GetTypeHash(Date.MonthSequenceIndex));
		Hash = HashCombine(Hash, GetTypeHash(Date.EventId));
		Hash = HashCombine(Hash, GetTypeHash(Date.bFixedEvent));
		return Hash;
	}

	bool IsValid() const
	{
		return Year > 0 && Month >= 1 && Month <= 12 && Day >= 1 && Day <= 31;
	}

	FString ToDateString() const
	{
		return FString::Printf(TEXT("%04d-%02d-%02d"), Year, Month, Day);
	}
};

USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_CalendarEventRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="日期", ToolTip="事件发生在每月的哪一天。", ClampMin=1, ClampMax=31))
	int32 Day = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="事件 ID", ToolTip="事件的唯一标识，供玩法逻辑识别。"))
	FName EventId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="事件名称", ToolTip="显示在日历和 HUD 上的名字。"))
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="HUD 图标", ToolTip="日历格子里显示的小图标。"))
	TSoftObjectPtr<UTexture2D> HUDIcon;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="图标颜色", ToolTip="HUD 图标的着色。"))
	FLinearColor HUDIconTint = FLinearColor(1.0f, 0.72f, 0.18f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="事件前随机日数", ToolTip="事件之前额外插入多少个随机游戏日。", ClampMin=0, UIMax=10))
	int32 RandomTownDaysBefore = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="事件后随机日数", ToolTip="事件之后额外插入多少个随机游戏日。", ClampMin=0, UIMax=10))
	int32 RandomTownDaysAfter = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="事件后结束本月", ToolTip="事件日过完后直接进入下个月，本月剩余日期不再排期。"))
	bool bEndMonthAfterEvent = false;
};

USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_MonthCalendarRule
{
	GENERATED_BODY()

	// 0 means this rule applies to all years for this month.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="适用年份", ToolTip="只对这一年生效；0 表示所有年份。", ClampMin=0))
	int32 Year = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="月份", ToolTip="这条规则作用于几月。", ClampMin=1, ClampMax=12))
	int32 Month = 1;

	// 0 means deterministic PRNG seed derived from Year * 100 + Month.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="随机种子", ToolTip="决定本月随机日怎么分布；0 表示按年月自动生成。", UDSCAdvanced="true"))
	int32 RandomSeed = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="无事件随机日数", ToolTip="没有固定事件的月份里，随机排几个游戏日。", ClampMin=0, UIMax=15))
	int32 RandomTownDaysWithoutEvents = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="额外随机日数", ToolTip="在固定事件之外，再额外加几个随机游戏日。", ClampMin=0, UIMax=15))
	int32 AdditionalRandomTownDays = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Calendar",
		meta=(DisplayName="固定事件", ToolTip="本月里固定发生的事件列表。"))
	TArray<FUDSC_CalendarEventRule> FixedEvents;
};
