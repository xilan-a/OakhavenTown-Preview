// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "SDQ_QuestState.generated.h"

UENUM(BlueprintType)
enum class ESDQ_QuestState : uint8
{
	Unstarted,
	Active,
	Succeeded,
	Failed
};
