// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/HB_CoreTypes.h"
#include "HB_SaveRecoveryTypes.generated.h"

/**
 * 坏数据与损坏报告 (HB-WP4)
 * 记录存档/流送恢复过程中检测到的坏数据并输出修复统计。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_CorruptionReport
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	int32 TotalRecordsInspected = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	int32 CorruptedRecordsSkipped = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	int32 DuplicateObjectIdsRepaired = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	int32 InvalidTransformsRepaired = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	int32 UnresolvedAssetIdsDropped = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	TArray<FString> IssuesLog;

	bool HasCorruption() const
	{
		return CorruptedRecordsSkipped > 0 || DuplicateObjectIdsRepaired > 0 || InvalidTransformsRepaired > 0 || UnresolvedAssetIdsDropped > 0;
	}
};
