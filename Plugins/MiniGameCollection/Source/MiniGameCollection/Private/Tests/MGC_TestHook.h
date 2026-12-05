// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Types/MGC_Types.h"
#include "MGC_TestHook.generated.h"

/** 自动化测试用委托触发记录钩子 */
UCLASS()
class UMGC_TestHook : public UObject
{
	GENERATED_BODY()

public:
	int32 SettleCount = 0;
	int64 LastMatchId = 0;
	int32 CountdownFinishedCount = 0;

	UFUNCTION()
	void OnSettled(const FMGC_MatchResult& Result)
	{
		++SettleCount;
		LastMatchId = Result.MatchId;
	}

	UFUNCTION()
	void OnCountdownFinished()
	{
		++CountdownFinishedCount;
	}
};
