// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/HB_LayoutTypes.h"
#include "Types/HB_ParcelTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HB_LayoutMigration.generated.h"

/**
 * 布局迁移诊断与统计报告 (HB-WP1.2)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_LayoutMigrationReport
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	int32 TotalRecordsInspected = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	int32 ValidRecordsRetained = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	int32 DuplicateObjectIdsRemapped = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	int32 InvalidObjectIdsFixed = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	int32 InvalidAssetIdsRemoved = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	int32 CorruptedTransformsFixed = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	int32 OutOfBoundsTransformsClamped = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	int32 SchemaVersionUpgradedFrom = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	int32 SchemaVersionUpgradedTo = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Migration")
	TArray<FString> MigrationMessages;

	bool HasModifications() const
	{
		return DuplicateObjectIdsRemapped > 0 || InvalidObjectIdsFixed > 0 ||
			   InvalidAssetIdsRemoved > 0 || CorruptedTransformsFixed > 0 ||
			   OutOfBoundsTransformsClamped > 0 || SchemaVersionUpgradedFrom != SchemaVersionUpgradedTo;
	}

	FString ToString() const
	{
		return FString::Printf(TEXT("Inspected: %d, Retained: %d, DuplicatesRemapped: %d, InvalidIdsFixed: %d, RemovedAssetIds: %d, CorruptTransformsFixed: %d, ClampedTransforms: %d, Schema: %d -> %d"),
			TotalRecordsInspected, ValidRecordsRetained, DuplicateObjectIdsRemapped, InvalidObjectIdsFixed, InvalidAssetIdsRemoved, CorruptedTransformsFixed, OutOfBoundsTransformsClamped, SchemaVersionUpgradedFrom, SchemaVersionUpgradedTo);
	}
};

/**
 * 布局迁移与数据完整性修复库 (HB-WP1.2)
 *
 * 负责旧版本字段升级、坏 Transform 修复、重复 ObjectId 去重/重映射、未知 AssetId 剔除
 * 以及严格校验恢复顺序：Parcel -> BuildReplication -> SnapRegistry -> Domain State -> Presentation。
 */
UCLASS()
class HOMELANDBUILDER_API UHB_LayoutMigrationLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 对输入的布局快照执行完整性校验与迁移修复
	 */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|Migration")
	static bool MigrateLayout(
		UPARAM(ref) FBuildLayoutState& InOutLayout,
		const FParcelDefinition& Definition,
		FHB_LayoutMigrationReport& OutReport,
		int32 TargetSchemaVersion = 2);

	/**
	 * 计算布局数据的快照哈希
	 */
	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|Migration")
	static int64 ComputeLayoutSnapshotHash(const FBuildLayoutState& Layout);

	/**
	 * 验证恢复顺序是否满足架构铁律：
	 * Parcel -> BuildReplication -> SnapRegistry -> DomainState -> Presentation
	 */
	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|Migration")
	static bool VerifyRestoreOrder(const TArray<FName>& ComponentRestoreSequence, FString& OutError);
};
