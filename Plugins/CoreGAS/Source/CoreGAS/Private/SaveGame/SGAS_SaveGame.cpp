// Copyright Cooker. All Rights Reserved.

#include "SaveGame/SGAS_SaveGame.h"
#include "SaveGame/CGAS_SaveGame.h"
#include "CoreGAS.h"

#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Subsystems/SGAS_SocialGraphSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UObjectIterator.h"

USGAS_SaveGame::USGAS_SaveGame()
{
	SaveVersion = LatestSaveVersion;
}

void USGAS_SaveGame::ResetEntries()
{
	Entries.Reset();
	SocialGraphEdges.Reset();
}

int32 USGAS_SaveGame::FindEntryIndex(const FName& SimNPCIdentifier) const
{
	for (int32 i = 0; i < Entries.Num(); ++i)
	{
		if (Entries[i].SimNPCIdentifier == SimNPCIdentifier) return i;
	}
	return INDEX_NONE;
}

bool USGAS_SaveGame::FindEntry(FName SimNPCIdentifier, FSGAS_NPCSaveEntry& OutEntry) const
{
	const int32 Index = FindEntryIndex(SimNPCIdentifier);
	if (Index == INDEX_NONE) return false;
	OutEntry = Entries[Index];
	return true;
}

bool USGAS_SaveGame::RemoveEntry(FName SimNPCIdentifier)
{
	const int32 Index = FindEntryIndex(SimNPCIdentifier);
	if (Index == INDEX_NONE) return false;
	Entries.RemoveAt(Index);
	return true;
}

bool USGAS_SaveGame::CaptureFromComponent(USGAS_NPCComponent* Component)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!Component) return false;

	const AActor* Owner = Component->GetOwner();
	if (Owner && !Owner->HasAuthority()) return false;

	const FName Identifier = Component->SimNPCIdentifier;
	if (Identifier.IsNone()) return false;

	// [CGAS-P2-26] 先结清 LOD2 休眠衰减，确保捕获最新权威状态
	if (Owner && Owner->HasAuthority() && !Component->IsPromotedToFullGAS())
	{
		if (const UWorld* World = Component->GetWorld())
		{
			if (USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>())
			{
				Component->AdvanceSimulation(SimSub->GetCurrentSimTime());
			}
		}
	}

	FSGAS_NPCSaveEntry Entry;
	Entry.SimNPCIdentifier = Identifier;
	Entry.RuntimeStats = Component->GetRuntimeStats();

	// 历史兼容格式：存储基于当前 TagRegistry 映射的 64 位位图（新开发请改用 UCGAS_SaveGame 或 ConvertToCGASSaveGame 迁移）
	if (Component->TagRegistry)
	{
		FGameplayTagContainer OwnedTags;
		Component->GetOwnedTagsContainer(OwnedTags);
		for (const FGameplayTag& Tag : OwnedTags)
		{
			const int32 BitIdx = Component->TagRegistry->GetBitIndex(Tag);
			if (BitIdx >= 0 && BitIdx < FSGAS_TagMask::MaxBits)
			{
				Entry.TagMask.Set(static_cast<uint8>(BitIdx));
			}
		}
	}

	const int32 Existing = FindEntryIndex(Identifier);
	if (Existing == INDEX_NONE)
	{
		Entries.Add(MoveTemp(Entry));
	}
	else
	{
		Entries[Existing] = MoveTemp(Entry);
	}
	return true;
}

bool USGAS_SaveGame::ApplyToComponent(USGAS_NPCComponent* Component) const
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!Component) return false;

	// [CGAS-P2-26] 强制服务端权威校验
	const AActor* Owner = Component->GetOwner();
	if (!Owner || !Owner->HasAuthority()) return false;

	const FName Identifier = Component->SimNPCIdentifier;
	if (Identifier.IsNone()) return false;

	FSGAS_NPCSaveEntry Entry;
	if (!FindEntry(Identifier, Entry)) return false;

	Component->RestoreState(Entry.RuntimeStats, Entry.TagMask);
	return true;
}

UWorld* USGAS_SaveGame::ResolveWorld(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	return GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
}

int32 USGAS_SaveGame::CaptureFromWorld(const UObject* WorldContextObject)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return 0;

	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	Entries.Reset();
	SocialGraphEdges.Reset();

	int32 Captured = 0;
	if (USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		TArray<USGAS_NPCComponent*> RegisteredComps;
		SimSub->GetAllRegisteredComponents(RegisteredComps);
		for (USGAS_NPCComponent* Comp : RegisteredComps)
		{
			if (!Comp || !IsValid(Comp) || Comp->SimNPCIdentifier.IsNone()) continue;
			if (CaptureFromComponent(Comp)) ++Captured;
		}
	}
	else
	{
		for (TObjectIterator<USGAS_NPCComponent> It; It; ++It)
		{
			USGAS_NPCComponent* Comp = *It;
			if (!Comp || Comp->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) || !IsValid(Comp) || Comp->GetWorld() != World) continue;
			if (CaptureFromComponent(Comp)) ++Captured;
		}
	}

	CaptureSocialGraphFromWorld(World);
	return Captured;
}

int32 USGAS_SaveGame::ApplyToWorld(const UObject* WorldContextObject) const
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return 0;
	if (SaveVersion < 1 || SaveVersion > LatestSaveVersion) return 0;

	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	int32 Applied = 0;
	if (USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		TArray<USGAS_NPCComponent*> RegisteredComps;
		SimSub->GetAllRegisteredComponents(RegisteredComps);
		for (USGAS_NPCComponent* Comp : RegisteredComps)
		{
			if (!Comp || !IsValid(Comp) || Comp->SimNPCIdentifier.IsNone()) continue;
			if (ApplyToComponent(Comp)) ++Applied;
		}
	}
	else
	{
		for (TObjectIterator<USGAS_NPCComponent> It; It; ++It)
		{
			USGAS_NPCComponent* Comp = *It;
			if (!Comp || Comp->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) || !IsValid(Comp) || Comp->GetWorld() != World) continue;
			if (ApplyToComponent(Comp)) ++Applied;
		}
	}

	ApplySocialGraphToWorld(World);
	return Applied;
}

int32 USGAS_SaveGame::CaptureSocialGraphFromWorld(const UObject* WorldContextObject)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return 0;

	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	SocialGraphEdges.Reset();
	if (const USGAS_SocialGraphSubsystem* SocialSub = USGAS_SocialGraphSubsystem::Get(World))
	{
		SocialSub->ExportEdgesForSave(SocialGraphEdges);
	}
	return SocialGraphEdges.Num();
}

int32 USGAS_SaveGame::ApplySocialGraphToWorld(const UObject* WorldContextObject) const
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return 0;
	if (SaveVersion < 1 || SaveVersion > LatestSaveVersion) return 0;
	if (SaveVersion == 1 && SocialGraphEdges.IsEmpty()) return 0;

	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	USGAS_SocialGraphSubsystem* SocialSub = USGAS_SocialGraphSubsystem::Get(World);
	if (!SocialSub || !SocialSub->HasSocialGraphAuthority()) return 0;

	SocialSub->ImportEdgesFromSave(SocialGraphEdges);
	return SocialSub->GetTotalEdgeCount();
}

bool USGAS_SaveGame::SaveToSlot(const FString& SlotName, int32 UserIndex)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (SlotName.IsEmpty()) return false;
	return UGameplayStatics::SaveGameToSlot(this, SlotName, UserIndex);
}

USGAS_SaveGame* USGAS_SaveGame::LoadFromSlot(const FString& SlotName, int32 UserIndex, bool bCreateIfMissing)
{
	if (SlotName.IsEmpty()) return nullptr;

	if (UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		USGAS_SaveGame* Loaded = Cast<USGAS_SaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex));
		if (!Loaded) return nullptr;
		if (Loaded->SaveVersion < 1 || Loaded->SaveVersion > LatestSaveVersion)
		{
			UE_LOG(LogCoreGAS, Error,
				TEXT("[SGAS_SaveGame] 存档槽 '%s' 的 SaveVersion (%d) 无效（支持范围 1..%d），已拒绝加载。"),
				*SlotName, Loaded->SaveVersion, LatestSaveVersion);
			return nullptr;
		}
		return Loaded;
	}

	if (bCreateIfMissing) return Cast<USGAS_SaveGame>(UGameplayStatics::CreateSaveGameObject(USGAS_SaveGame::StaticClass()));

	return nullptr;
}

bool USGAS_SaveGame::SaveWorldSimGASToSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (SlotName.IsEmpty()) return false;

	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return false;

	USGAS_SaveGame* SaveGame = Cast<USGAS_SaveGame>(
		UGameplayStatics::CreateSaveGameObject(USGAS_SaveGame::StaticClass()));
	if (!SaveGame) return false;

	SaveGame->CaptureFromWorld(WorldContextObject);
	return SaveGame->SaveToSlot(SlotName, UserIndex);
}

int32 USGAS_SaveGame::LoadWorldSimGASFromSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return 0;
	if (SlotName.IsEmpty()) return 0;

	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	USGAS_SaveGame* SaveGame = LoadFromSlot(SlotName, UserIndex, /*bCreateIfMissing=*/false);
	if (!SaveGame) return 0;

	return SaveGame->ApplyToWorld(WorldContextObject);
}

UCGAS_SaveGame* USGAS_SaveGame::ConvertToCGASSaveGame(const USGAS_SaveGame* LegacySave, const USGAS_StatRegistry* StatRegistry, const USGAS_TagRegistry* TagRegistry)
{
	if (!LegacySave) return nullptr;

	UCGAS_SaveGame* UnifiedSave = NewObject<UCGAS_SaveGame>(GetTransientPackage());
	if (!UnifiedSave) return nullptr;

	const UCGAS_DeveloperSettings* Settings = UCGAS_DeveloperSettings::Get();
	const USGAS_StatRegistry* EffectiveStatReg = StatRegistry ? StatRegistry : (Settings ? Settings->LoadDefaultSimStatRegistry() : nullptr);
	const USGAS_TagRegistry* EffectiveTagReg = TagRegistry ? TagRegistry : (Settings ? Settings->LoadDefaultSimTagRegistry() : nullptr);

	for (const FSGAS_NPCSaveEntry& LegacyEntry : LegacySave->Entries)
	{
		if (LegacyEntry.SimNPCIdentifier.IsNone()) continue;

		FCGAS_SaveEntry NewEntry;
		NewEntry.Identifier = LegacyEntry.SimNPCIdentifier.ToString();
		NewEntry.EntryType = ECGAS_SaveEntryType::SimNPC;

		// 1. 转换全部 0..31 物理槽位属性为 Tag -> uint8
		if (EffectiveStatReg)
		{
			TArray<FSGAS_StatId> AllIds;
			EffectiveStatReg->GetAllStatIds(AllIds);
			for (const FSGAS_StatId& StatId : AllIds)
			{
				if (!StatId.IsValid()) continue;
				uint8 SlotIdx = static_cast<uint8>(INDEX_NONE);
				if (EffectiveStatReg->TryGetSlotIndex(StatId, SlotIdx) && SlotIdx < FSGAS_RuntimeStats::NumStats)
				{
					NewEntry.Snapshot.SimStatValues.Add(StatId.Tag, LegacyEntry.RuntimeStats.GetStatBySlot(SlotIdx));
				}
			}
		}
		else
		{
			for (uint8 i = 0; i < static_cast<uint8>(ESGAS_Stat::MAX_STATS); ++i)
			{
				const ESGAS_Stat Stat = static_cast<ESGAS_Stat>(i);
				const FSGAS_StatId StatId = FSGAS_StatId::FromLegacyEnum(Stat);
				if (StatId.IsValid())
				{
					NewEntry.Snapshot.SimStatValues.Add(StatId.Tag, LegacyEntry.RuntimeStats.GetStat(Stat));
				}
			}
		}

		// 2. 将 64 位位图通过 TagRegistry 解析回持久化 Tag 名称列表
		if (EffectiveTagReg)
		{
			for (uint8 Bit = 0; Bit < FSGAS_TagMask::MaxBits; ++Bit)
			{
				if (!LegacyEntry.TagMask.Has(Bit)) continue;
				const FGameplayTag Tag = EffectiveTagReg->GetTagByBit(Bit);
				if (Tag.IsValid() && !EffectiveTagReg->IsTagDeprecated(Tag))
				{
					NewEntry.Snapshot.SimStateTags.AddUnique(Tag);
				}
			}
		}

		UnifiedSave->Entries.Add(MoveTemp(NewEntry));
	}

	return UnifiedSave;
}
