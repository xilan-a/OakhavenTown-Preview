// Copyright @Xilan

#include "SaveGame/NI_SaveGame.h"

#include "Actors/NI_PortableContainerActor.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Subsystems/NI_PickupPersistenceSubsystem.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Types/NI_GameplayTags.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"

namespace
{
bool MatchesInventoryOwnerAndComponent(
	const FNI_InventorySaveData& SaveData,
	const UNI_InventoryBaseComponent* Inventory)
{
	if (!IsValid(Inventory) || SaveData.bUsesExplicitInventoryId ||
		SaveData.OwnerActorPath.IsEmpty() || SaveData.ComponentName.IsNone() ||
		SaveData.ComponentName != Inventory->GetFName())
	{
		return false;
	}

	const AActor* OwnerActor = Inventory->GetOwner();
	if (!IsValid(OwnerActor)) return false;

	return UNI_InventoryStatics::NormalizePieObjectPath(SaveData.OwnerActorPath) ==
		UNI_InventoryStatics::NormalizePieObjectPath(OwnerActor);
}

bool SanitizeAndMigrateInventorySaveData(FNI_InventorySaveData& InOutSaveData, int32 SourceSaveVersion)
{
	const bool bMigratingFromOlderVersion = SourceSaveVersion < UNI_SaveGame::LatestSaveVersion;

	InOutSaveData.Money = FMath::Max(0, InOutSaveData.Money);
	InOutSaveData.InventorySlotCount = FMath::Max(1, InOutSaveData.InventorySlotCount);
	InOutSaveData.HotbarSlotCount = FMath::Clamp(InOutSaveData.HotbarSlotCount, 1, 9);
	InOutSaveData.SelectedHotbarIndex = FMath::Clamp(
		InOutSaveData.SelectedHotbarIndex, 0, FMath::Max(0, InOutSaveData.HotbarSlotCount - 1));
	InOutSaveData.InteractionLockTimeoutSeconds = FMath::Max(1.0f, InOutSaveData.InteractionLockTimeoutSeconds);

	for (FNI_InventoryItemSaveData& ItemData : InOutSaveData.Items)
	{
		if (bMigratingFromOlderVersion)
		{
			if (!ItemData.ItemManifest.GetInstanceId().IsValid())
			{
				ItemData.ItemManifest.EnsureValidInstanceId();
			}
			if (ItemData.ItemManifest.GetSchemaVersion() <= 0)
			{
				ItemData.ItemManifest.SetSchemaVersion(1);
			}
			if (!ItemData.ItemTag.IsValid() && ItemData.ItemManifest.GetItemTypeTag().IsValid())
			{
				ItemData.ItemTag = ItemData.ItemManifest.GetItemTypeTag();
			}
		}
	}

	for (TPair<FGameplayTag, FNI_InventoryItemSaveData>& EquipPair : InOutSaveData.EquippedItems)
	{
		if (bMigratingFromOlderVersion && !EquipPair.Value.ItemManifest.GetInstanceId().IsValid())
		{
			EquipPair.Value.ItemManifest.EnsureValidInstanceId();
		}
	}

	for (auto It = InOutSaveData.LightweightItems.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() <= 0)
		{
			It.RemoveCurrent();
		}
	}

	return bMigratingFromOlderVersion;
}
}

UNI_SaveGame::UNI_SaveGame()
{
	SaveVersion = LatestSaveVersion;
}

void UNI_SaveGame::ResetInventories()
{
	Inventories.Reset();
	PickedUpWorldActorIds.Reset();
	PartialPickupQuantities.Reset();
	bWasMigratedOnLoad = false;
}

bool UNI_SaveGame::MigrateAndSanitizeSaveData()
{
	if (SaveVersion > LatestSaveVersion)
	{
		UE_LOG(LogTemp, Error,
			TEXT("[NI SaveGame] Unsupported future SaveVersion %d (LatestSaveVersion = %d). Refusing migration."),
			SaveVersion, LatestSaveVersion);
		return false;
	}

	const int32 OriginalVersion = SaveVersion;
	bool bMigrated = OriginalVersion < LatestSaveVersion;

	for (FNI_InventorySaveData& InvData : Inventories)
	{
		if (SanitizeAndMigrateInventorySaveData(InvData, OriginalVersion))
		{
			bMigrated = true;
		}
	}

	PickedUpWorldActorIds.RemoveAll([](const FString& Entry) { return Entry.IsEmpty(); });
	for (auto It = PartialPickupQuantities.CreateIterator(); It; ++It)
	{
		if (It.Key().IsEmpty() || It.Value() <= 0)
		{
			It.RemoveCurrent();
		}
	}

	if (bMigrated)
	{
		SaveVersion = LatestSaveVersion;
		bWasMigratedOnLoad = true;
	}
	return bMigrated;
}

bool UNI_SaveGame::CaptureInventory(UNI_InventoryBaseComponent* Inventory)
{
	if (!IsValid(Inventory)) return false;

	FNI_InventorySaveData SaveData = Inventory->CaptureInventorySaveData();
	if (SaveData.InventoryId.IsNone()) return false;

	const int32 ExistingIndex = FindInventoryDataIndex(SaveData.InventoryId);
	if (ExistingIndex != INDEX_NONE)
	{
		Inventories[ExistingIndex] = MoveTemp(SaveData);
	}
	else
	{
		Inventories.Add(MoveTemp(SaveData));
	}

	return true;
}

int32 UNI_SaveGame::CaptureInventoriesFromWorld(
	const UObject* WorldContextObject, bool bRequireExplicitInventoryId)
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	Inventories.Reset();
	PickedUpWorldActorIds.Reset();
	PartialPickupQuantities.Reset();

	if (UNI_PickupPersistenceSubsystem* PickupSubsystem = World->GetSubsystem<UNI_PickupPersistenceSubsystem>())
	{
		PickupSubsystem->GetPickedUpActorIds(PickedUpWorldActorIds);
		PickupSubsystem->GetPartialPickupQuantities(PartialPickupQuantities);
	}

	int32 CapturedCount = 0;
	for (TActorIterator<AActor> ActorIt(World); ActorIt; ++ActorIt)
	{
		AActor* Actor = *ActorIt;
		if (!IsValid(Actor) || Actor->IsA<ANI_PortableContainerActor>()) continue;

		TArray<UNI_InventoryBaseComponent*> InventoryComponents;
		Actor->GetComponents(InventoryComponents);
		for (UNI_InventoryBaseComponent* Inventory : InventoryComponents)
		{
			if (!IsValid(Inventory)) continue;

			if (bRequireExplicitInventoryId &&
				!Inventory->HasExplicitPersistentInventoryId())
			{
				continue;
			}

			if (CaptureInventory(Inventory))
			{
				++CapturedCount;
			}
		}
	}

	return CapturedCount;
}

bool UNI_SaveGame::ApplyToInventoryWithReport(
	UNI_InventoryBaseComponent* Inventory, FNI_SaveRestoreReport& OutReport) const
{
	OutReport = FNI_SaveRestoreReport();
	if (!IsValid(Inventory)) return false;

	if (SaveVersion > LatestSaveVersion)
	{
		UE_LOG(LogTemp, Error,
			TEXT("[NI SaveGame] Cannot apply SaveGame with unsupported SaveVersion %d > %d."),
			SaveVersion, LatestSaveVersion);
		return false;
	}

	const FName InventoryId = Inventory->GetResolvedInventoryPersistentId();
	FNI_InventorySaveData SaveData;
	bool bFound = FindInventoryData(InventoryId, SaveData);

	if (!bFound)
	{
		for (const FNI_InventorySaveData& CandidateData : Inventories)
		{
			if (MatchesInventoryOwnerAndComponent(CandidateData, Inventory))
			{
				SaveData = CandidateData;
				bFound = true;
				break;
			}
		}
	}

	if (!bFound) return false;

	const bool bMigrated = bWasMigratedOnLoad || SanitizeAndMigrateInventorySaveData(SaveData, SaveVersion);

	const int64 PreRevision = Inventory->GetServerRevision();
	const int32 PreLostCount = SaveData.LostAndFoundItems.Num();
	const int32 TotalRequested = SaveData.Items.Num() + SaveData.LightweightItems.Num();
	const bool bSuccess = Inventory->ApplyInventorySaveData(SaveData);

	const TArray<FNI_LostAndFoundEntry>& PostLostAndFound = Inventory->GetLostAndFoundItems();
	const int32 AddedLostCount = FMath::Max(0, PostLostAndFound.Num() - PreLostCount);

	// 区分“前置拒绝（无权限 / 空 InventoryId 等未修改库存）”与“部分恢复成功但含 LostAndFound 条目”
	if (!bSuccess && Inventory->GetServerRevision() == PreRevision && AddedLostCount == 0)
	{
		OutReport = FNI_SaveRestoreReport();
		return false;
	}

	OutReport.TotalItemsRequested = TotalRequested;
	OutReport.ItemsSuccessfullyRestored = Inventory->GetAllInventoryItems().Num() + Inventory->GetLightweightItemCount();
	OutReport.LostAndFoundEntriesAdded = AddedLostCount;
	OutReport.bVersionMigrationApplied = bMigrated;

	int32 MissingDefCount = 0;
	const FGameplayTag MissingDefTag = NI::LostAndFound::Reason::MissingDefinition.GetTag();
	for (int32 Index = PreLostCount; Index < PostLostAndFound.Num(); ++Index)
	{
		if (PostLostAndFound[Index].FailureReasonTag.MatchesTagExact(MissingDefTag))
		{
			++MissingDefCount;
		}
	}
	OutReport.UnknownDefinitionsSkipped = MissingDefCount;
	return bSuccess;
}

bool UNI_SaveGame::ApplyToInventory(
	UNI_InventoryBaseComponent* Inventory) const
{
	FNI_SaveRestoreReport Report;
	return ApplyToInventoryWithReport(Inventory, Report);
}

int32 UNI_SaveGame::ApplyInventoriesToWorld(
	const UObject* WorldContextObject) const
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	if (SaveVersion > LatestSaveVersion)
	{
		UE_LOG(LogTemp, Error,
			TEXT("[NI SaveGame] Refusing ApplyInventoriesToWorld for unsupported SaveVersion %d > %d."),
			SaveVersion, LatestSaveVersion);
		return 0;
	}

	if (UNI_PickupPersistenceSubsystem* PickupSubsystem = World->GetSubsystem<UNI_PickupPersistenceSubsystem>())
	{
		PickupSubsystem->SetPickedUpActorIds(PickedUpWorldActorIds);
		PickupSubsystem->SetPartialPickupQuantities(PartialPickupQuantities);
		PickupSubsystem->RemovePickedUpActorsFromWorld();
	}

	int32 AppliedCount = 0;
	for (TActorIterator<AActor> ActorIt(World); ActorIt; ++ActorIt)
	{
		AActor* Actor = *ActorIt;
		if (!IsValid(Actor) || Actor->IsA<ANI_PortableContainerActor>()) continue;

		TArray<UNI_InventoryBaseComponent*> InventoryComponents;
		Actor->GetComponents(InventoryComponents);
		for (UNI_InventoryBaseComponent* Inventory : InventoryComponents)
		{
			if (ApplyToInventory(Inventory))
			{
				++AppliedCount;
			}
		}
	}

	return AppliedCount;
}

bool UNI_SaveGame::FindInventoryData(FName InventoryId,
	FNI_InventorySaveData& OutData) const
{
	const int32 FoundIndex = FindInventoryDataIndex(InventoryId);
	if (FoundIndex == INDEX_NONE) return false;

	OutData = Inventories[FoundIndex];
	return true;
}

bool UNI_SaveGame::RemoveInventoryData(FName InventoryId)
{
	const int32 FoundIndex = FindInventoryDataIndex(InventoryId);
	if (FoundIndex == INDEX_NONE) return false;

	Inventories.RemoveAt(FoundIndex);
	return true;
}

bool UNI_SaveGame::SaveToSlot(const FString& SlotName, int32 UserIndex)
{
	if (SlotName.IsEmpty()) return false;

	SaveVersion = LatestSaveVersion;
	return UGameplayStatics::SaveGameToSlot(this, SlotName, UserIndex);
}

UNI_SaveGame* UNI_SaveGame::LoadFromSlot(const FString& SlotName,
	int32 UserIndex, bool bCreateIfMissing)
{
	if (!SlotName.IsEmpty() &&
		UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		if (UNI_SaveGame* LoadedSave = Cast<UNI_SaveGame>(
				UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex)))
		{
			LoadedSave->MigrateAndSanitizeSaveData();
			return LoadedSave;
		}
	}

	if (!bCreateIfMissing) return nullptr;

	return Cast<UNI_SaveGame>(
		UGameplayStatics::CreateSaveGameObject(UNI_SaveGame::StaticClass()));
}

UNI_SaveGame* UNI_SaveGame::CreateFromWorld(
	const UObject* WorldContextObject, bool bRequireExplicitInventoryId)
{
	UNI_SaveGame* SaveGame = Cast<UNI_SaveGame>(
		UGameplayStatics::CreateSaveGameObject(UNI_SaveGame::StaticClass()));
	if (!IsValid(SaveGame)) return nullptr;

	SaveGame->CaptureInventoriesFromWorld(WorldContextObject,
		bRequireExplicitInventoryId);
	return SaveGame;
}

bool UNI_SaveGame::SaveWorldInventoriesToSlot(
	const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex,
	bool bRequireExplicitInventoryId)
{
	UNI_SaveGame* SaveGame =
		CreateFromWorld(WorldContextObject, bRequireExplicitInventoryId);
	return IsValid(SaveGame) && SaveGame->SaveToSlot(SlotName, UserIndex);
}

int32 UNI_SaveGame::LoadWorldInventoriesFromSlot(
	const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex)
{
	UNI_SaveGame* SaveGame = LoadFromSlot(SlotName, UserIndex, false);
	return IsValid(SaveGame)
			   ? SaveGame->ApplyInventoriesToWorld(WorldContextObject)
			   : 0;
}

int32 UNI_SaveGame::FindInventoryDataIndex(FName InventoryId) const
{
	if (InventoryId.IsNone()) return INDEX_NONE;

	const int32 ExactIndex = Inventories.IndexOfByPredicate(
		[InventoryId](const FNI_InventorySaveData& SaveData)
		{
			return SaveData.InventoryId == InventoryId;
		});
	if (ExactIndex != INDEX_NONE) return ExactIndex;

	const FString NormalizedInventoryId =
		UNI_InventoryStatics::NormalizePieObjectPath(InventoryId.ToString());
	return Inventories.IndexOfByPredicate(
		[&NormalizedInventoryId](const FNI_InventorySaveData& SaveData)
		{
			return !SaveData.InventoryId.IsNone() &&
				UNI_InventoryStatics::NormalizePieObjectPath(SaveData.InventoryId.ToString()) ==
					NormalizedInventoryId;
		});
}

UWorld* UNI_SaveGame::ResolveWorld(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;

	if (UWorld* DirectWorld = Cast<UWorld>(
			const_cast<UObject*>(WorldContextObject)))
	{
		return DirectWorld;
	}

	if (GEngine)
	{
		return GEngine->GetWorldFromContextObject(WorldContextObject,
			EGetWorldErrorMode::ReturnNull);
	}

	return WorldContextObject->GetWorld();
}
