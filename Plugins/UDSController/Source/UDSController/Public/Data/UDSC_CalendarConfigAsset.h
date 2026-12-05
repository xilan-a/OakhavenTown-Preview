// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Types/UDSC_CalendarTypes.h"
#include "UDSC_CalendarConfigAsset.generated.h"

UCLASS(BlueprintType)
class UDSCONTROLLER_API UUDSC_CalendarConfigAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Calendar|Mode",
		meta=(DisplayName="日历模式", ToolTip="决定游戏里的日子怎么排。"))
	EUDSC_CalendarMode CalendarMode = EUDSC_CalendarMode::SparseEventDriven;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Calendar|FixedDays",
		meta=(DisplayName="每月天数", ToolTip="固定月长模式下，每个月有几天。",
			EditCondition="CalendarMode==EUDSC_CalendarMode::FixedDaysPerMonth", ClampMin=1, ClampMax=31))
	int32 FixedDaysCount = 28;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Calendar|Sparse",
		meta=(DisplayName="默认随机日数", ToolTip="没有单独规则的月份，默认随机排几个游戏日。",
			EditCondition="CalendarMode==EUDSC_CalendarMode::SparseEventDriven", ClampMin=0, UIMax=15))
	int32 DefaultRandomDaysWithoutEvents = 3;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Calendar|Sparse",
		meta=(DisplayName="按月规则", ToolTip="给特定月份单独配置随机日数和固定事件。",
			EditCondition="CalendarMode==EUDSC_CalendarMode::SparseEventDriven"))
	TArray<FUDSC_MonthCalendarRule> MonthRules;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Calendar|CustomSequence",
		meta=(DisplayName="日期序列", ToolTip="自定义序列模式下，游戏日按这个列表依次推进。",
			EditCondition="CalendarMode==EUDSC_CalendarMode::CustomDateSequence"))
	TArray<FUDSC_CalendarDate> CustomSequence;

	// Core APIs
	UFUNCTION(BlueprintCallable, Category="UDSC|Calendar")
	TArray<FUDSC_CalendarDate> BuildMonthSchedule(int32 Year, int32 Month) const;

	UFUNCTION(BlueprintCallable, Category="UDSC|Calendar")
	bool GetNextDate(const FUDSC_CalendarDate& CurrentDate, FUDSC_CalendarDate& OutNextDate) const;

	// Helper utilities
	const FUDSC_MonthCalendarRule* FindMonthRule(int32 Year, int32 Month) const;
	int32 GetDaysInMonth(int32 Year, int32 Month) const;
	static bool IsLeapYear(int32 Year);
	static TArray<FUDSC_CalendarDate> BuildMonthScheduleForRule(
		int32 Year,
		int32 Month,
		const FUDSC_MonthCalendarRule* Rule,
		int32 DefaultRandomDays = 3);
};
