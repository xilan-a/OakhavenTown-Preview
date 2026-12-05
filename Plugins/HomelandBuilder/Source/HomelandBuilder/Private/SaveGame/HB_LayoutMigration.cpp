// Copyright Epic Games, Inc. All Rights Reserved.

#include "SaveGame/HB_LayoutMigration.h"

#include "HomelandBuilderLog.h"

bool UHB_LayoutMigrationLibrary::MigrateLayout(
	FBuildLayoutState& InOutLayout,
	const FParcelDefinition& Definition,
	FHB_LayoutMigrationReport& OutReport,
	int32 TargetSchemaVersion)
{
	OutReport = FHB_LayoutMigrationReport();
	OutReport.SchemaVersionUpgradedFrom = Definition.SchemaVersion;
	OutReport.SchemaVersionUpgradedTo = TargetSchemaVersion;
	OutReport.TotalRecordsInspected = InOutLayout.PlacedObjects.Num();

	if (!InOutLayout.ParcelId.IsValid() && Definition.ParcelId.IsValid())
	{
		InOutLayout.ParcelId = Definition.ParcelId;
	}

	TSet<FGuid> SeenGuids;
	TArray<FPlacedObjectRecord> CleanedRecords;
	CleanedRecords.Reserve(InOutLayout.PlacedObjects.Num());

	for (int32 Index = 0; Index < InOutLayout.PlacedObjects.Num(); ++Index)
	{
		FPlacedObjectRecord Record = InOutLayout.PlacedObjects[Index];

		// 1. 资产有效性校验
		if (!Record.AssetId.IsValid())
		{
			++OutReport.InvalidAssetIdsRemoved;
			OutReport.MigrationMessages.Add(FString::Printf(TEXT("Item[%d]: Removed invalid/empty AssetId."), Index));
			continue;
		}

		// 2. 标识符有效性校验
		if (!Record.ObjectId.IsValid())
		{
			Record.ObjectId = FPlacedObjectId(FGuid::NewGuid());
			++OutReport.InvalidObjectIdsFixed;
			OutReport.MigrationMessages.Add(FString::Printf(TEXT("Item[%d]: Fixed empty ObjectId to %s."), Index, *Record.ObjectId.Value.ToString()));
		}

		// 3. 重复标识符去重与重映射
		if (SeenGuids.Contains(Record.ObjectId.Value))
		{
			const FGuid OldGuid = Record.ObjectId.Value;
			Record.ObjectId = FPlacedObjectId(FGuid::NewGuid());
			++OutReport.DuplicateObjectIdsRemapped;
			OutReport.MigrationMessages.Add(FString::Printf(TEXT("Item[%d]: Remapped duplicate ObjectId %s -> %s."), Index, *OldGuid.ToString(), *Record.ObjectId.Value.ToString()));
		}
		SeenGuids.Add(Record.ObjectId.Value);

		// 4. 空间变换损坏校验与修复 (NaN / Inf)
		bool bTransformFixed = false;
		if (Record.Transform.Location.ContainsNaN() || !FMath::IsFinite(Record.Transform.Location.X) || !FMath::IsFinite(Record.Transform.Location.Y) || !FMath::IsFinite(Record.Transform.Location.Z))
		{
			Record.Transform.Location = FVector::ZeroVector;
			bTransformFixed = true;
		}

		if (Record.Transform.Rotation.ContainsNaN() ||
			!FMath::IsFinite(Record.Transform.Rotation.Pitch) ||
			!FMath::IsFinite(Record.Transform.Rotation.Yaw) ||
			!FMath::IsFinite(Record.Transform.Rotation.Roll))
		{
			Record.Transform.Rotation = FRotator::ZeroRotator;
			bTransformFixed = true;
		}
		else
		{
			Record.Transform.Rotation.Normalize();
		}

		const FVector& Scale = Record.Transform.Scale3D;
		if (Scale.ContainsNaN() ||
			!FMath::IsFinite(Scale.X) || !FMath::IsFinite(Scale.Y) || !FMath::IsFinite(Scale.Z) ||
			Scale.X <= 0.0 || Scale.Y <= 0.0 || Scale.Z <= 0.0 ||
			Scale.IsNearlyZero())
		{
			Record.Transform.Scale3D = FVector::OneVector;
			bTransformFixed = true;
		}
		else if (Scale.X < HB_WireLimits::MinValidScaleComponent || Scale.X > 100.0 ||
			Scale.Y < HB_WireLimits::MinValidScaleComponent || Scale.Y > 100.0 ||
			Scale.Z < HB_WireLimits::MinValidScaleComponent || Scale.Z > 100.0)
		{
			Record.Transform.Scale3D.X = FMath::Clamp(Scale.X, HB_WireLimits::MinValidScaleComponent, 100.0);
			Record.Transform.Scale3D.Y = FMath::Clamp(Scale.Y, HB_WireLimits::MinValidScaleComponent, 100.0);
			Record.Transform.Scale3D.Z = FMath::Clamp(Scale.Z, HB_WireLimits::MinValidScaleComponent, 100.0);
			bTransformFixed = true;
		}

		if (bTransformFixed)
		{
			++OutReport.CorruptedTransformsFixed;
			OutReport.MigrationMessages.Add(FString::Printf(TEXT("Item[%d]: Repaired corrupted Transform for ObjectId %s."), Index, *Record.ObjectId.Value.ToString()));
		}

		// 5. 极端异常坐标裁剪保护（与 HB_SaveRecovery::MaxValidCoordinateExtent 对齐）
		constexpr double MaxSensibleCoordinate = HB_WireLimits::MaxValidCoordinateExtent;
		if (FMath::Abs(Record.Transform.Location.X) > MaxSensibleCoordinate ||
			FMath::Abs(Record.Transform.Location.Y) > MaxSensibleCoordinate ||
			FMath::Abs(Record.Transform.Location.Z) > MaxSensibleCoordinate)
		{
			Record.Transform.Location.X = FMath::Clamp(Record.Transform.Location.X, -MaxSensibleCoordinate, MaxSensibleCoordinate);
			Record.Transform.Location.Y = FMath::Clamp(Record.Transform.Location.Y, -MaxSensibleCoordinate, MaxSensibleCoordinate);
			Record.Transform.Location.Z = FMath::Clamp(Record.Transform.Location.Z, -MaxSensibleCoordinate, MaxSensibleCoordinate);
			++OutReport.OutOfBoundsTransformsClamped;
			OutReport.MigrationMessages.Add(FString::Printf(TEXT("Item[%d]: Clamped out-of-bounds coordinates for ObjectId %s."), Index, *Record.ObjectId.Value.ToString()));
		}

		if (Record.RuntimeState.Num() > HB_WireLimits::MaxRuntimeStateBytes)
		{
			Record.RuntimeState.Reset();
			OutReport.MigrationMessages.Add(FString::Printf(TEXT("Item[%d]: Cleared oversized RuntimeState for ObjectId %s."), Index, *Record.ObjectId.Value.ToString()));
		}
		if (Record.Revision < 0) Record.Revision = 0;

		// 6. 关联地皮 Id 校正
		if (!Record.ParcelId.IsValid() && InOutLayout.ParcelId.IsValid())
		{
			Record.ParcelId = InOutLayout.ParcelId;
		}

		CleanedRecords.Add(Record);
		++OutReport.ValidRecordsRetained;
	}

	if (InOutLayout.Revision < 0) InOutLayout.Revision = 0;
	InOutLayout.PlacedObjects = MoveTemp(CleanedRecords);
	UE_LOG(LogHomelandBuilder, Log, TEXT("UHB_LayoutMigrationLibrary: Migration completed. %s"), *OutReport.ToString());
	return true;
}

int64 UHB_LayoutMigrationLibrary::ComputeLayoutSnapshotHash(const FBuildLayoutState& Layout)
{
	return Layout.CalculateLayoutHash();
}

bool UHB_LayoutMigrationLibrary::VerifyRestoreOrder(const TArray<FName>& ComponentRestoreSequence, FString& OutError)
{
	// 架构恢复铁律：Parcel -> BuildReplication -> SnapRegistry -> DomainState -> Presentation
	static const TArray<FName> CanonicalOrder = {
		FName(TEXT("Parcel")),
		FName(TEXT("BuildReplication")),
		FName(TEXT("SnapRegistry")),
		FName(TEXT("DomainState")),
		FName(TEXT("Presentation"))
	};

	int32 LastFoundIndex = -1;
	for (const FName& Stage : CanonicalOrder)
	{
		const int32 FoundIndex = ComponentRestoreSequence.IndexOfByKey(Stage);
		if (FoundIndex == INDEX_NONE)
		{
			OutError = FString::Printf(TEXT("Missing mandatory restore stage: '%s'"), *Stage.ToString());
			return false;
		}

		if (FoundIndex < LastFoundIndex)
		{
			OutError = FString::Printf(TEXT("Restore stage '%s' at index %d violates sequence prerequisite (previous stage was at %d)"), *Stage.ToString(), FoundIndex, LastFoundIndex);
			return false;
		}
		LastFoundIndex = FoundIndex;
	}

	OutError.Empty();
	return true;
}
