// Copyright Epic Games, Inc. All Rights Reserved.

#include "SaveGame/HBF_SaveGame.h"

#include "Actors/HBF_PlantActor.h"
#include "Actors/HBF_SoilActor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HomelandBuilderLog.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Kismet/GameplayStatics.h"

UHBF_SaveGame::UHBF_SaveGame()
{
	SaveVersion = LatestSaveVersion;
}

void UHBF_SaveGame::ResetFarming()
{
	Plants.Reset();
	Soils.Reset();
	WildPreferredSoils.Reset();
	SavedTimeVersion = FHBF_TimeVersion();
	SavedCurrentSeason = EHBF_Season::Spring;
	SavedFarmWorldSeed = 0;
}

bool UHBF_SaveGame::CaptureFromSubsystem(UHBF_FarmingSubsystem* Subsystem)
{
	if (!IsValid(Subsystem)) return false;

	Plants.Reset();
	Soils.Reset();
	WildPreferredSoils.Reset();

	const TMap<FGuid, FHBF_PlantInstanceData>& PlantTable = Subsystem->GetPlantTable();
	Plants.Reserve(PlantTable.Num());
	for (const TPair<FGuid, FHBF_PlantInstanceData>& Pair : PlantTable)
	{
		FHBF_PlantSaveEntry Entry;
		Entry.PlacedObjectId = Pair.Key;
		Entry.Data = Pair.Value;
		Plants.Add(MoveTemp(Entry));
	}

	const TMap<FGuid, FHBF_SoilData>& SoilTable = Subsystem->GetSoilTable();
	Soils.Reserve(SoilTable.Num());
	for (const TPair<FGuid, FHBF_SoilData>& Pair : SoilTable)
	{
		FHBF_SoilSaveEntry Entry;
		Entry.SoilId = Pair.Key;
		Entry.Data = Pair.Value;
		Soils.Add(MoveTemp(Entry));
	}

	WildPreferredSoils = Subsystem->GetWildPreferredSoils().Array();
	SavedTimeVersion = Subsystem->GetLastProcessedTimeVersion();
	SavedCurrentSeason = Subsystem->GetCurrentSeason();
	SavedFarmWorldSeed = Subsystem->GetFarmWorldSeed();

	return true;
}

bool UHBF_SaveGame::ApplyToSubsystem(UHBF_FarmingSubsystem* Subsystem) const
{
	if (!IsValid(Subsystem) || !Subsystem->HasAuthority()) return false;

	UWorld* World = Subsystem->GetWorld();
	UHB_ParcelRegistry* ParcelRegistry = World ? UHB_ParcelRegistry::Get(World) : nullptr;
	const TArray<AParcelRuntimeActor*> AllParcels = ParcelRegistry ? ParcelRegistry->GetAllParcels() : TArray<AParcelRuntimeActor*>();

	TSet<FGuid> LiveSoilActorIds;
	TSet<FGuid> LivePlantActorIds;
	if (World)
	{
		for (TActorIterator<AHBF_SoilActor> It(World); It; ++It)
		{
			if (IsValid(*It) && (*It)->GetPlacedObjectId().IsValid())
			{
				LiveSoilActorIds.Add((*It)->GetPlacedObjectId());
			}
		}
		for (TActorIterator<AHBF_PlantActor> It(World); It; ++It)
		{
			if (IsValid(*It) && (*It)->GetPlacedObjectId().IsValid())
			{
				LivePlantActorIds.Add((*It)->GetPlacedObjectId());
			}
		}
	}

	auto FindParcelContainingObject = [ParcelRegistry, &AllParcels](const FParcelId& HintParcelId, const FPlacedObjectId& ObjectId) -> FParcelId
	{
		if (!ParcelRegistry || !ObjectId.IsValid()) return FParcelId();
		if (HintParcelId.IsValid())
		{
			if (AParcelRuntimeActor* HintParcel = ParcelRegistry->FindParcel(HintParcelId))
			{
				const UHB_BuildReplicationComponent* RepComp = HintParcel->GetBuildReplicationComponent();
				if (RepComp && RepComp->ContainsObject(ObjectId)) return HintParcelId;
			}
		}
		for (AParcelRuntimeActor* ParcelActor : AllParcels)
		{
			if (!IsValid(ParcelActor)) continue;
			const UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
			if (RepComp && RepComp->ContainsObject(ObjectId))
			{
				return ParcelActor->GetParcelDefinition().ParcelId;
			}
		}
		return FParcelId();
	};

	auto IsOrphanObject = [ParcelRegistry, &AllParcels, &FindParcelContainingObject](
		FParcelId& InOutParcelId,
		const FGuid& KeyId,
		const FPlacedObjectId& ObjectId,
		const TSet<FGuid>& LiveActorIds) -> bool
	{
		if (LiveActorIds.Contains(KeyId) || (ObjectId.IsValid() && LiveActorIds.Contains(ObjectId.Value)))
		{
			return false;
		}
		if (!ParcelRegistry || AllParcels.Num() == 0 || !ObjectId.IsValid()) return false;

		const FParcelId MatchedParcel = FindParcelContainingObject(InOutParcelId, ObjectId);
		if (MatchedParcel.IsValid())
		{
			InOutParcelId = MatchedParcel;
			return false;
		}

		// 仅当目标地皮已加载进世界、且所有已注册地皮的 BuildReplicationComponent 与场景实时 Actor 中均无此对象时才裁剪。
		return InOutParcelId.IsValid() && ParcelRegistry->FindParcel(InOutParcelId) != nullptr;
	};

	TMap<FGuid, FHBF_PlantInstanceData> PlantTable;
	PlantTable.Reserve(Plants.Num());
	for (const FHBF_PlantSaveEntry& Entry : Plants)
	{
		if (!Entry.PlacedObjectId.IsValid()) continue;
		FHBF_PlantInstanceData RestoredPlant = Entry.Data;
		const FPlacedObjectId PlantObjId = RestoredPlant.OwningObjectId.IsValid()
			? RestoredPlant.OwningObjectId
			: FPlacedObjectId(Entry.PlacedObjectId);
		if (IsOrphanObject(RestoredPlant.OwningParcel, Entry.PlacedObjectId, PlantObjId, LivePlantActorIds))
		{
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("HBF_SaveGame: pruned orphan plant %s missing from BuildReplicationComponent."),
				*Entry.PlacedObjectId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
			continue;
		}
		PlantTable.Add(Entry.PlacedObjectId, RestoredPlant);
	}
	Subsystem->OverwritePlantTable(PlantTable);

	// Soil 只恢复「动态状态」，不恢复「配置」。
	//
	// FHBF_SoilData 里混了两类字段：
	//   - 动态状态：bIsWatered / ActiveFertilizerTag / FertilizerDaysRemaining —— 必须从存档恢复；
	//   - 配置：DryVariantBits / WateredVariantBits / bIsOutdoor / WateringCanTag / OwningParcel / OwningObjectId
	//     —— 真值来自关卡里的土壤交互桥接组件，由它在 BeginPlay 注册。
	const TMap<FGuid, FHBF_SoilData>& LiveSoilTable = Subsystem->GetSoilTable();
	const TSet<FGuid> LiveWildPreferred = Subsystem->GetWildPreferredSoils();
	TMap<FGuid, FHBF_SoilData> SoilTable;
	SoilTable.Reserve(FMath::Max(Soils.Num(), LiveSoilTable.Num()));
	TSet<FGuid> PrunedSoilIds;
	for (const FHBF_SoilSaveEntry& Entry : Soils)
	{
		if (!Entry.SoilId.IsValid()) continue;

		// 以存档条目为基底，若该地块此刻已经注册过就用现场配置覆盖配置字段。
		FHBF_SoilData Merged = Entry.Data;
		if (const FHBF_SoilData* Live = LiveSoilTable.Find(Entry.SoilId))
		{
			Merged.DryVariantBits = Live->DryVariantBits;
			Merged.WateredVariantBits = Live->WateredVariantBits;
			Merged.bIsOutdoor = Live->bIsOutdoor;
			if (Live->WateringCanTag.IsValid())
			{
				Merged.WateringCanTag = Live->WateringCanTag;
			}
			if (Live->OwningParcel.IsValid())
			{
				Merged.OwningParcel = Live->OwningParcel;
			}
			if (Live->OwningObjectId.IsValid())
			{
				Merged.OwningObjectId = Live->OwningObjectId;
			}
		}

		const FPlacedObjectId SoilObjId = Merged.OwningObjectId.IsValid()
			? Merged.OwningObjectId
			: FPlacedObjectId(Entry.SoilId);
		if (IsOrphanObject(Merged.OwningParcel, Entry.SoilId, SoilObjId, LiveSoilActorIds))
		{
			PrunedSoilIds.Add(Entry.SoilId);
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("HBF_SaveGame: pruned orphan soil %s missing from BuildReplicationComponent."),
				*Entry.SoilId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
			continue;
		}
		SoilTable.Add(Entry.SoilId, Merged);
	}

	// 存档里没有、但当前世界已注册的地块要保留（新加的地、或存档之后才放下的地）。
	for (const TPair<FGuid, FHBF_SoilData>& LivePair : LiveSoilTable)
	{
		if (PrunedSoilIds.Contains(LivePair.Key)) continue;
		if (!SoilTable.Contains(LivePair.Key))
		{
			SoilTable.Add(LivePair.Key, LivePair.Value);
		}
	}
	Subsystem->OverwriteSoilTable(SoilTable);

	// 恢复 WildPreferredSoils（仅保留仍存在于 SoilTable 中的合法条目）
	TSet<FGuid> RestoredWildPreferred;
	for (const FGuid& WildId : WildPreferredSoils)
	{
		if (WildId.IsValid() && SoilTable.Contains(WildId))
		{
			RestoredWildPreferred.Add(WildId);
		}
	}
	for (const FGuid& LiveWildId : LiveWildPreferred)
	{
		if (LiveWildId.IsValid() && SoilTable.Contains(LiveWildId))
		{
			RestoredWildPreferred.Add(LiveWildId);
		}
	}
	Subsystem->OverwriteWildPreferredSoils(RestoredWildPreferred);

	Subsystem->SetLastProcessedTimeVersion(SavedTimeVersion);
	Subsystem->SetCurrentSeason(SavedCurrentSeason);
	// v1/v2 旧存档无 FarmWorldSeed，保留现场随机种子而非退化为默认值 1337
	if (SaveVersion >= 3 && SavedFarmWorldSeed != 0)
	{
		Subsystem->SetFarmWorldSeed(SavedFarmWorldSeed);
	}

	if (World && ParcelRegistry)
	{
		// 同步恢复的 Soils 变体（干/湿）到服务端布局复制组件
		for (const TPair<FGuid, FHBF_SoilData>& Pair : SoilTable)
		{
			const FHBF_SoilData& Soil = Pair.Value;
			if (Soil.OwningParcel.IsValid() && Soil.OwningObjectId.IsValid())
			{
				if (AParcelRuntimeActor* ParcelActor = ParcelRegistry->FindParcel(Soil.OwningParcel))
				{
					if (UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent())
					{
						const int32 SoilVariant = Soil.bIsWatered ? Soil.WateredVariantBits : Soil.DryVariantBits;
						RepComp->ServerUpdateVariant(Soil.OwningObjectId, SoilVariant);
					}
				}
			}
		}

		// 同步恢复的 Plants 变体（生长阶段/成熟/枯死）到服务端布局复制组件
		for (const TPair<FGuid, FHBF_PlantInstanceData>& Pair : PlantTable)
		{
			const FHBF_PlantInstanceData& Plant = Pair.Value;
			if (Plant.OwningParcel.IsValid() && Plant.OwningObjectId.IsValid())
			{
				if (AParcelRuntimeActor* ParcelActor = ParcelRegistry->FindParcel(Plant.OwningParcel))
				{
					if (UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent())
					{
						const UHBF_PlantAssetDefinition* PlantDef = Subsystem->GetPlantDefinitionByAssetId(Plant.AssetId);
						const int32 GrowthDays = PlantDef ? FMath::Max(1, PlantDef->GrowthDaysPerStage) : 1;
						const int32 NumStages = PlantDef ? FMath::Max(1, PlantDef->NumGrowthStages) : 1;
						const int32 Stage = FMath::Clamp(Plant.DaysGrown / GrowthDays, 0, NumStages - 1);
						const bool bReady = Subsystem->IsPlantReadyToHarvest(Plant.OwningObjectId);
						const int32 PackedStage = (Plant.bIsDead && PlantDef && PlantDef->DeadVariantBits >= 0) ? PlantDef->DeadVariantBits : Stage;
						const int32 PackedBits = HBF_CropVariantFlags::Pack(PackedStage, bReady, Plant.bIsDead, SavedCurrentSeason);
						RepComp->ServerUpdateVariant(Plant.OwningObjectId, PackedBits);
					}
				}
			}
		}
	}

	// 同步恢复的每块土壤视觉与 RuntimeState（含肥料标签、剩余天数、湿度）至场景 Actor 与权威复制组件
	for (const TPair<FGuid, FHBF_SoilData>& Pair : SoilTable)
	{
		Subsystem->SyncSoilVisualStateToWorld(Pair.Key);
	}

	return true;
}

int32 UHBF_SaveGame::CaptureFromWorld(const UObject* WorldContextObject)
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client)
	{
		return 0;
	}

	UHBF_FarmingSubsystem* Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!Subsystem)
	{
		return 0;
	}

	if (!CaptureFromSubsystem(Subsystem))
	{
		return 0;
	}

	return Plants.Num() + Soils.Num();
}

int32 UHBF_SaveGame::ApplyToWorld(const UObject* WorldContextObject) const
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client)
	{
		return 0;
	}

	UHBF_FarmingSubsystem* Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!Subsystem)
	{
		return 0;
	}

	if (!ApplyToSubsystem(Subsystem))
	{
		return 0;
	}

	return Plants.Num() + Soils.Num();
}

bool UHBF_SaveGame::SaveToSlot(const FString& SlotName, int32 UserIndex)
{
	if (SlotName.IsEmpty())
	{
		return false;
	}
	SaveVersion = LatestSaveVersion;
	return UGameplayStatics::SaveGameToSlot(this, SlotName, UserIndex);
}

UHBF_SaveGame* UHBF_SaveGame::LoadFromSlot(const FString& SlotName, int32 UserIndex, bool bCreateIfMissing)
{
	if (!SlotName.IsEmpty() && UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		if (UHBF_SaveGame* Loaded = Cast<UHBF_SaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex)))
		{
			// 版本比本构建还新 —— 里面可能有本版本无法解释的字段，套用只会得到一份错乱的农场。
			// 宁可当作「没有存档」，也不要静默地加载未来版本的数据。
			if (Loaded->SaveVersion > LatestSaveVersion)
			{
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("HBF_SaveGame: slot '%s' has version %d which is newer than the supported version %d; ignoring it."),
					*SlotName, Loaded->SaveVersion, LatestSaveVersion);
			}
			else
			{
				return Loaded;
			}
		}
	}

	if (!bCreateIfMissing) return nullptr;

	return Cast<UHBF_SaveGame>(UGameplayStatics::CreateSaveGameObject(UHBF_SaveGame::StaticClass()));
}

bool UHBF_SaveGame::SaveWorldFarmingToSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex)
{
	if (SlotName.IsEmpty()) return false;
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return false;
	UHBF_FarmingSubsystem* Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!Subsystem) return false;

	UHBF_SaveGame* SaveGame = Cast<UHBF_SaveGame>(UGameplayStatics::CreateSaveGameObject(UHBF_SaveGame::StaticClass()));
	if (!IsValid(SaveGame)) return false;
	if (!SaveGame->CaptureFromSubsystem(Subsystem)) return false;
	return SaveGame->SaveToSlot(SlotName, UserIndex);
}

int32 UHBF_SaveGame::LoadWorldFarmingFromSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex)
{
	UHBF_SaveGame* SaveGame = LoadFromSlot(SlotName, UserIndex, false);
	return IsValid(SaveGame) ? SaveGame->ApplyToWorld(WorldContextObject) : 0;
}

UWorld* UHBF_SaveGame::ResolveWorld(const UObject* WorldContextObject)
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

UHBF_FarmingSubsystem* UHBF_SaveGame::ResolveSubsystem(const UObject* WorldContextObject)
{
	UWorld* World = ResolveWorld(WorldContextObject);
	return World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
}
