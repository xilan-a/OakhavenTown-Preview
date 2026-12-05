// Copyright Epic Games, Inc. All Rights Reserved.

#include "SaveGame/HB_SaveGame.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HomelandBuilderLog.h"
#include "Kismet/GameplayStatics.h"
#include "SaveGame/HB_LayoutMigration.h"
#include "SaveGame/HB_SaveRecovery.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"

UHB_SaveGame::UHB_SaveGame()
{
	SaveVersion = LatestSaveVersion;
}

void UHB_SaveGame::ResetParcels()
{
	Parcels.Reset();
}

bool UHB_SaveGame::CaptureParcel(AParcelRuntimeActor* Parcel)
{
	if (!IsValid(Parcel))
	{
		return false;
	}

	const FParcelDefinition Definition = Parcel->GetParcelDefinition();
	if (!Definition.ParcelId.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Verbose,
			TEXT("HB_SaveGame: skipping CaptureParcel for '%s' (invalid ParcelId)."),
			*Parcel->GetName());
		return false;
	}

	const FParcelRuntimeState RuntimeState = Parcel->GetRuntimeState();
	const FBuildLayoutState LayoutSnapshot = Parcel->GetLayoutState();

	FHB_ParcelSaveEntry Entry;
	Entry.ParcelId = Definition.ParcelId;
	Entry.BudgetTotal = FMath::Max(0, RuntimeState.BudgetTotal);
	Entry.BudgetRemaining = Entry.BudgetTotal > 0
		? FMath::Clamp(RuntimeState.BudgetRemaining, 0, Entry.BudgetTotal)
		: FMath::Max(0, RuntimeState.BudgetRemaining);
	Entry.LayoutRevision = FMath::Max(0, LayoutSnapshot.Revision);
	Entry.RuntimeTags = RuntimeState.RuntimeTags;
	Entry.PlacedObjects = LayoutSnapshot.PlacedObjects;
	Entry.LayoutChecksum = FHB_SaveRecovery::ComputeParcelEntryChecksum(Entry);

	const int32 ExistingIndex = FindParcelEntryIndex(Entry.ParcelId);
	if (ExistingIndex != INDEX_NONE)
	{
		Parcels[ExistingIndex] = MoveTemp(Entry);
	}
	else
	{
		Parcels.Add(MoveTemp(Entry));
	}

	return true;
}

bool UHB_SaveGame::ApplyToParcel(AParcelRuntimeActor* Parcel) const
{
	if (!IsValid(Parcel)) return false;

	if (!Parcel->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("HB_SaveGame::ApplyToParcel called without authority on '%s'."),
			*Parcel->GetName());
		return false;
	}

	const FParcelDefinition Definition = Parcel->GetParcelDefinition();
	const FParcelId ParcelId = Definition.ParcelId;
	if (!ParcelId.IsValid()) return false;

	FHB_ParcelSaveEntry Entry;
	if (!FindParcelEntry(ParcelId, Entry)) return false;

	if (Entry.LayoutChecksum != 0u)
	{
		const uint32 ComputedChecksum = FHB_SaveRecovery::ComputeParcelEntryChecksum(Entry);
		if (ComputedChecksum != Entry.LayoutChecksum)
		{
			UE_LOG(LogHomelandBuilder, Error,
				TEXT("HB_SaveGame::ApplyToParcel rejected corrupted save entry for parcel %s (stored CRC=0x%08X, computed CRC=0x%08X)."),
				*ParcelId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
				Entry.LayoutChecksum,
				ComputedChecksum);
			return false;
		}
	}

	// Stage 1: Disaster recovery sanitization before applying to authority.
	FHB_CorruptionReport CorruptionReport;
	FHB_SaveRecovery::SanitizeParcelSaveEntry(Entry, CorruptionReport);
	if (CorruptionReport.HasCorruption())
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("HB_SaveGame::ApplyToParcel sanitized corrupted records on parcel %s (inspected=%d, skipped=%d, dupIds=%d, badTransforms=%d, droppedAssets=%d)."),
			*ParcelId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
			CorruptionReport.TotalRecordsInspected,
			CorruptionReport.CorruptedRecordsSkipped,
			CorruptionReport.DuplicateObjectIdsRepaired,
			CorruptionReport.InvalidTransformsRepaired,
			CorruptionReport.UnresolvedAssetIdsDropped);
	}

	// Stage 2: Schema migration & integrity checks.
	FBuildLayoutState NewLayout;
	NewLayout.ParcelId = ParcelId;
	NewLayout.Revision = FMath::Max(0, Entry.LayoutRevision);
	NewLayout.PlacedObjects = Entry.PlacedObjects;

	FHB_LayoutMigrationReport MigrationReport;
	UHB_LayoutMigrationLibrary::MigrateLayout(NewLayout, Definition, MigrationReport, LatestSaveVersion);

	// Restore runtime state.
	FParcelRuntimeState NewRuntimeState = Parcel->GetRuntimeState();
	NewRuntimeState.ParcelId = ParcelId;
	NewRuntimeState.BudgetTotal = FMath::Max(0, Entry.BudgetTotal);
	NewRuntimeState.BudgetRemaining = NewRuntimeState.BudgetTotal > 0
		? FMath::Clamp(Entry.BudgetRemaining, 0, NewRuntimeState.BudgetTotal)
		: FMath::Max(0, Entry.BudgetRemaining);
	NewRuntimeState.RuntimeTags = Entry.RuntimeTags;
	NewRuntimeState.Revision = FMath::Max(0, NewLayout.Revision);
	NewRuntimeState.LayoutSnapshotHash = NewLayout.CalculateLayoutHash();
	Parcel->SetRuntimeState(NewRuntimeState);

	// Restore replicated layout.
	Parcel->SetLayoutState(NewLayout);

	return true;
}

int32 UHB_SaveGame::CaptureFromWorld(const UObject* WorldContextObject)
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client)
	{
		return 0;
	}

	Parcels.Reset();

	UHB_ParcelRegistry* Registry = World->GetSubsystem<UHB_ParcelRegistry>();
	if (!Registry)
	{
		return 0;
	}

	int32 CapturedCount = 0;
	for (AParcelRuntimeActor* Parcel : Registry->GetAllParcels())
	{
		if (CaptureParcel(Parcel))
		{
			++CapturedCount;
		}
	}
	return CapturedCount;
}

int32 UHB_SaveGame::ApplyToWorld(const UObject* WorldContextObject) const
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client)
	{
		return 0;
	}

	UHB_ParcelRegistry* Registry = World->GetSubsystem<UHB_ParcelRegistry>();
	if (!Registry)
	{
		return 0;
	}

	int32 AppliedCount = 0;
	for (AParcelRuntimeActor* Parcel : Registry->GetAllParcels())
	{
		if (ApplyToParcel(Parcel))
		{
			++AppliedCount;
		}
	}
	return AppliedCount;
}

bool UHB_SaveGame::FindParcelEntry(FParcelId ParcelId, FHB_ParcelSaveEntry& OutEntry) const
{
	const int32 Index = FindParcelEntryIndex(ParcelId);
	if (Index == INDEX_NONE)
	{
		return false;
	}
	OutEntry = Parcels[Index];
	return true;
}

bool UHB_SaveGame::RemoveParcelEntry(FParcelId ParcelId)
{
	const int32 Index = FindParcelEntryIndex(ParcelId);
	if (Index == INDEX_NONE)
	{
		return false;
	}
	Parcels.RemoveAt(Index);
	return true;
}

bool UHB_SaveGame::SaveToSlot(const FString& SlotName, int32 UserIndex)
{
	if (SlotName.IsEmpty())
	{
		return false;
	}
	SaveVersion = LatestSaveVersion;
	return UGameplayStatics::SaveGameToSlot(this, SlotName, UserIndex);
}

UHB_SaveGame* UHB_SaveGame::LoadFromSlot(const FString& SlotName, int32 UserIndex, bool bCreateIfMissing)
{
	if (!SlotName.IsEmpty() && UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		if (UHB_SaveGame* Loaded = Cast<UHB_SaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex)))
		{
			// 版本比本构建新 → 拒绝加载。里面可能含本版本无法解释的布局数据，
			// 套用会得到一份错乱的地皮，而且会在下一次保存时把玩家的新版存档覆盖成旧格式。
			if (Loaded->SaveVersion > LatestSaveVersion)
			{
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("HB_SaveGame: slot '%s' has version %d which is newer than the supported version %d; ignoring it."),
					*SlotName, Loaded->SaveVersion, LatestSaveVersion);
			}
			else
			{
				return Loaded;
			}
		}
	}

	if (!bCreateIfMissing)
	{
		return nullptr;
	}

	return Cast<UHB_SaveGame>(UGameplayStatics::CreateSaveGameObject(UHB_SaveGame::StaticClass()));
}

bool UHB_SaveGame::SaveWorldHomelandToSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex)
{
	if (SlotName.IsEmpty()) return false;

	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("HB_SaveGame::SaveWorldHomelandToSlot rejected: invalid world or non-authority client."));
		return false;
	}

	UHB_SaveGame* SaveGame = Cast<UHB_SaveGame>(UGameplayStatics::CreateSaveGameObject(UHB_SaveGame::StaticClass()));
	if (!IsValid(SaveGame)) return false;

	const int32 CapturedCount = SaveGame->CaptureFromWorld(WorldContextObject);
	if (CapturedCount <= 0)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("HB_SaveGame::SaveWorldHomelandToSlot aborted: captured 0 parcels; refusing to overwrite slot '%s'."),
			*SlotName);
		return false;
	}

	return SaveGame->SaveToSlot(SlotName, UserIndex);
}

int32 UHB_SaveGame::LoadWorldHomelandFromSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex)
{
	UHB_SaveGame* SaveGame = LoadFromSlot(SlotName, UserIndex, false);
	return IsValid(SaveGame) ? SaveGame->ApplyToWorld(WorldContextObject) : 0;
}

int32 UHB_SaveGame::FindParcelEntryIndex(const FParcelId& ParcelId) const
{
	if (!ParcelId.IsValid())
	{
		return INDEX_NONE;
	}
	return Parcels.IndexOfByPredicate(
		[ParcelId](const FHB_ParcelSaveEntry& Entry)
		{
			return Entry.ParcelId.Value == ParcelId.Value;
		});
}

UWorld* UHB_SaveGame::ResolveWorld(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject))
	{
		return nullptr;
	}
	if (UWorld* DirectWorld = Cast<UWorld>(const_cast<UObject*>(WorldContextObject)))
	{
		return DirectWorld;
	}
	if (GEngine)
	{
		return GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	}
	return WorldContextObject->GetWorld();
}
