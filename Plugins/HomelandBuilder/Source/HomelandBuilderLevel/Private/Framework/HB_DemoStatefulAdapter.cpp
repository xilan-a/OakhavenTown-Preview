// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/HB_DemoStatefulAdapter.h"
#include "Utils/HB_DemoTags.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Data/HB_AssetDefinitions.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace
{
	UGameInstance* ResolveDemoAdapterGameInstance(const UObject* WorldContextObject)
	{
		if (!IsValid(WorldContextObject)) return nullptr;
		if (const UGameInstance* GI = Cast<UGameInstance>(WorldContextObject)) return const_cast<UGameInstance*>(GI);
		if (const UWorld* World = WorldContextObject->GetWorld()) return World->GetGameInstance();
		return nullptr;
	}
}

TWeakPtr<FHB_DemoStatefulAdapter> FHB_DemoStatefulAdapter::ActiveInstance = nullptr;
TMap<TWeakObjectPtr<UGameInstance>, TWeakPtr<FHB_DemoStatefulAdapter>> FHB_DemoStatefulAdapter::InstanceByGameInstance;

TSharedRef<FHB_DemoStatefulAdapter> FHB_DemoStatefulAdapter::Create(const UObject* WorldContextObject)
{
	TSharedRef<FHB_DemoStatefulAdapter> NewAdapter = MakeShared<FHB_DemoStatefulAdapter>();
	SetActiveInstance(NewAdapter, WorldContextObject);
	return NewAdapter;
}

void FHB_DemoStatefulAdapter::SetActiveInstance(TSharedPtr<FHB_DemoStatefulAdapter> InAdapter, const UObject* WorldContextObject)
{
	for (auto It = InstanceByGameInstance.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !It.Value().IsValid()) It.RemoveCurrent();
	}

	if (UGameInstance* GI = ResolveDemoAdapterGameInstance(WorldContextObject))
	{
		if (InAdapter.IsValid())
		{
			InstanceByGameInstance.Add(GI, InAdapter);
			if (!ActiveInstance.IsValid() || (WorldContextObject && WorldContextObject->GetWorld() && WorldContextObject->GetWorld()->GetNetMode() != NM_Client))
			{
				ActiveInstance = InAdapter;
			}
		}
		else
		{
			InstanceByGameInstance.Remove(GI);
		}
		return;
	}

	ActiveInstance = InAdapter;
}

void FHB_DemoStatefulAdapter::ClearActiveInstanceIfMatches(const TSharedPtr<FHB_DemoStatefulAdapter>& ExpectedAdapter, const UObject* WorldContextObject)
{
	if (!ExpectedAdapter.IsValid()) return;

	if (UGameInstance* GI = ResolveDemoAdapterGameInstance(WorldContextObject))
	{
		if (TWeakPtr<FHB_DemoStatefulAdapter>* Found = InstanceByGameInstance.Find(GI))
		{
			if (Found->Pin() == ExpectedAdapter)
			{
				InstanceByGameInstance.Remove(GI);
			}
		}
	}

	if (ActiveInstance.Pin() == ExpectedAdapter)
	{
		ActiveInstance.Reset();
	}
}

TSharedPtr<FHB_DemoStatefulAdapter> FHB_DemoStatefulAdapter::Get(const UObject* WorldContextObject)
{
	if (UGameInstance* GI = ResolveDemoAdapterGameInstance(WorldContextObject))
	{
		if (const TWeakPtr<FHB_DemoStatefulAdapter>* Found = InstanceByGameInstance.Find(GI))
		{
			if (TSharedPtr<FHB_DemoStatefulAdapter> Pinned = Found->Pin()) return Pinned;
		}
		return nullptr;
	}

	if (TSharedPtr<FHB_DemoStatefulAdapter> Pinned = ActiveInstance.Pin()) return Pinned;
	return nullptr;
}

void FHB_DemoStatefulAdapter::PopulateInitialItems(TMap<FGameplayTag, int32>& OutItemCounts, int32 Amount)
{
	if (Amount <= 0) return;

	// Tools
	OutItemCounts.Add(HB_DemoTags::Tools::WateringCan, 1);
	OutItemCounts.Add(HB_DemoTags::Tools::GoldenWateringCan, 1);

	// Materials
	OutItemCounts.Add(HB_DemoTags::Mat::Wood, Amount);
	OutItemCounts.Add(HB_DemoTags::Mat::Stone, Amount);

	// Seeds
	OutItemCounts.Add(HB_DemoTags::Seed::Carrot, Amount);
	OutItemCounts.Add(HB_DemoTags::Seed::Blueberry, Amount);
	OutItemCounts.Add(HB_DemoTags::Seed::AppleSapling, Amount);
	OutItemCounts.Add(HB_DemoTags::Seed::Pumpkin, Amount);

	// Fertilizers (Speed, Yield, Luck, Quality, WaterRetention)
	OutItemCounts.Add(HB_DemoTags::Fertilizer::Item::Speed, Amount);
	OutItemCounts.Add(HB_DemoTags::Fertilizer::Item::Yield, Amount);
	OutItemCounts.Add(HB_DemoTags::Fertilizer::Item::Luck, Amount);
	OutItemCounts.Add(HB_DemoTags::Fertilizer::Item::Quality, Amount);
	OutItemCounts.Add(HB_DemoTags::Fertilizer::Item::WaterRetention, Amount);

	OutItemCounts.Add(HB_DemoTags::Fertilizer::Speed, Amount);
	OutItemCounts.Add(HB_DemoTags::Fertilizer::Yield, Amount);
	OutItemCounts.Add(HB_DemoTags::Fertilizer::Luck, Amount);
	OutItemCounts.Add(HB_DemoTags::Fertilizer::Quality, Amount);
	OutItemCounts.Add(HB_DemoTags::Fertilizer::WaterRetention, Amount);

	// Building items
	OutItemCounts.Add(HB_DemoTags::Build::Floor, Amount);
	OutItemCounts.Add(HB_DemoTags::Build::Wall, Amount);
	OutItemCounts.Add(HB_DemoTags::Build::WallDecor, Amount);
	OutItemCounts.Add(HB_DemoTags::Build::Ceiling, Amount);
	OutItemCounts.Add(HB_DemoTags::Build::Lamp, Amount);
	OutItemCounts.Add(HB_DemoTags::Build::Table, Amount);
	OutItemCounts.Add(HB_DemoTags::Build::TableDecor, Amount);
	OutItemCounts.Add(HB_DemoTags::Build::SlopePillar, Amount);
	OutItemCounts.Add(HB_DemoTags::Build::Beacon, Amount);
	OutItemCounts.Add(HB_DemoTags::Build::Soil, Amount);
}

FHB_DemoStatefulAdapter::FHB_DemoStatefulAdapter()
{
	DefaultEntry.PlayerMoney = 1500;
	PopulateInitialItems(DefaultEntry.ItemCounts, 50);

	InitialTemplateEntry.PlayerMoney = 1500;
	PopulateInitialItems(InitialTemplateEntry.ItemCounts, 50);

	// Populate fertilizer mappings (Duration = 3 days)
	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::Item::Speed,          { HB_DemoTags::Fertilizer::Speed, 3 });
	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::Item::Yield,          { HB_DemoTags::Fertilizer::Yield, 3 });
	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::Item::Luck,           { HB_DemoTags::Fertilizer::Luck,  3 });
	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::Item::Quality,        { HB_DemoTags::Fertilizer::Quality, 3 });
	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::Item::WaterRetention, { HB_DemoTags::Fertilizer::WaterRetention, 3 });

	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::Speed,                { HB_DemoTags::Fertilizer::Speed, 3 });
	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::Yield,                { HB_DemoTags::Fertilizer::Yield, 3 });
	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::Luck,                 { HB_DemoTags::Fertilizer::Luck,  3 });
	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::Quality,              { HB_DemoTags::Fertilizer::Quality, 3 });
	FertilizerItemMap.Add(HB_DemoTags::Fertilizer::WaterRetention,       { HB_DemoTags::Fertilizer::WaterRetention, 3 });
}

void FHB_DemoStatefulAdapter::PruneStalePlayerEntries() const
{
	for (auto It = PlayerEntries.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
}

void FHB_DemoStatefulAdapter::RemovePlayerEntry(APlayerController* PC)
{
	if (PC) PlayerEntries.Remove(TWeakObjectPtr<APlayerController>(PC));
	PruneStalePlayerEntries();
}

FHB_DemoStatefulAdapter::FPlayerStateEntry& FHB_DemoStatefulAdapter::ResolveEntryMutable(APlayerController* PC) const
{
	if (!IsValid(PC)) return DefaultEntry;
	TWeakObjectPtr<APlayerController> Key(PC);
	if (FPlayerStateEntry* Found = PlayerEntries.Find(Key)) return *Found;

	PruneStalePlayerEntries();
	FPlayerStateEntry& Created = PlayerEntries.Add(Key);
	Created.PlayerMoney = 1500;
	PopulateInitialItems(Created.ItemCounts, 50);
	return Created;
}

const FHB_DemoStatefulAdapter::FPlayerStateEntry& FHB_DemoStatefulAdapter::ResolveEntryConst(APlayerController* PC) const
{
	if (!IsValid(PC)) return DefaultEntry;
	if (const FPlayerStateEntry* Found = PlayerEntries.Find(TWeakObjectPtr<APlayerController>(PC)))
	{
		return *Found;
	}
	return InitialTemplateEntry;
}

bool FHB_DemoStatefulAdapter::AggregateTemplateRequirements(
	const TArray<FHB_InventoryResourceRequirement>& Requirements,
	TMap<FGameplayTag, int32>& OutTotals)
{
	OutTotals.Reset();
	for (const FHB_InventoryResourceRequirement& Req : Requirements)
	{
		if (!Req.ItemTag.IsValid() || Req.Count <= 0) continue;
		int32& Total = OutTotals.FindOrAdd(Req.ItemTag);
		if (Total > MAX_int32 - Req.Count) return false;
		Total += Req.Count;
	}
	return true;
}

bool FHB_DemoStatefulAdapter::HasItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity) const
{
	if (Quantity <= 0) return true;
	if (!ItemTag.IsValid()) return false;
	return ResolveEntryConst(PC).ItemCounts.FindRef(ItemTag) >= Quantity;
}

bool FHB_DemoStatefulAdapter::ConsumeItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity)
{
	if (Quantity <= 0) return true;
	if (!ItemTag.IsValid()) return false;
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	const int32 Current = Entry.ItemCounts.FindRef(ItemTag);
	if (Current < Quantity) return false;
	const int32 Remaining = Current - Quantity;
	if (Remaining > 0)
	{
		Entry.ItemCounts.Add(ItemTag, Remaining);
	}
	else
	{
		Entry.ItemCounts.Remove(ItemTag);
	}
	NotifyInventoryChanged(PC);
	return true;
}

bool FHB_DemoStatefulAdapter::GrantItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity)
{
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	if (Entry.bSimulateInventoryFull) return false;
	if (Quantity <= 0 || !ItemTag.IsValid()) return false;
	if (Entry.bSimulateRestrictedCapacity && !Entry.ItemCounts.Contains(ItemTag) && Entry.ItemCounts.Num() >= Entry.RestrictedCapacityMaxSlots) return false;
	Entry.ItemCounts.FindOrAdd(ItemTag) += Quantity;
	NotifyInventoryChanged(PC);
	return true;
}

int32 FHB_DemoStatefulAdapter::GrantItemCount(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity)
{
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	if (Entry.bSimulateInventoryFull) return 0;
	if (Quantity <= 0 || !ItemTag.IsValid()) return 0;
	if (Entry.bSimulateRestrictedCapacity && !Entry.ItemCounts.Contains(ItemTag) && Entry.ItemCounts.Num() >= Entry.RestrictedCapacityMaxSlots) return 0;
	int32 ActualGranted = Quantity;
	if (Entry.bSimulateRestrictedCapacity) ActualGranted = FMath::Min(Quantity, Entry.RestrictedCapacityMaxSlots);
	if (ActualGranted > 0)
	{
		Entry.ItemCounts.FindOrAdd(ItemTag) += ActualGranted;
		NotifyInventoryChanged(PC);
	}
	return ActualGranted;
}

bool FHB_DemoStatefulAdapter::CanAddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) const
{
	const FPlayerStateEntry& Entry = ResolveEntryConst(PC);
	if (Entry.bSimulateInventoryFull) return false;
	if (Entry.bSimulateRestrictedCapacity)
	{
		int32 NewDistinctSlots = 0;
		for (const auto& Pair : Items)
		{
			if (Pair.Key.IsValid() && Pair.Value > 0 && !Entry.ItemCounts.Contains(Pair.Key))
			{
				NewDistinctSlots++;
			}
		}
		if (Entry.ItemCounts.Num() + NewDistinctSlots > Entry.RestrictedCapacityMaxSlots) return false;
	}
	return true;
}

bool FHB_DemoStatefulAdapter::AddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items)
{
	if (!CanAddItems(PC, Items)) return false;
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	for (const auto& Pair : Items)
	{
		if (Pair.Key.IsValid() && Pair.Value > 0)
		{
			Entry.ItemCounts.FindOrAdd(Pair.Key) += Pair.Value;
		}
	}
	NotifyInventoryChanged(PC);
	return true;
}

bool FHB_DemoStatefulAdapter::CanAffordBuildingPlacement(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) const
{
	(void)AssetId;
	if (!ItemTag.IsValid()) return true;
	return HasItem(PC, ItemTag, 1);
}

bool FHB_DemoStatefulAdapter::CanAffordBuildingPlacementCount(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag, int32 Quantity) const
{
	(void)AssetId;
	if (!ItemTag.IsValid()) return true;
	return HasItem(PC, ItemTag, Quantity);
}

void FHB_DemoStatefulAdapter::OnBuildingPlacementCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag)
{
	(void)AssetId;
	if (ItemTag.IsValid()) ConsumeItem(PC, ItemTag, 1);
}

void FHB_DemoStatefulAdapter::OnBuildingRemovalCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag)
{
	if (!ItemTag.IsValid()) return;
	if (AssetId.IsValid())
	{
		if (const UHB_BuildAssetRegistry* Registry = UHB_BuildAssetRegistry::Get(PC))
		{
			if (const UBuildingAssetDefinition* AssetDef = Registry->FindAssetDefinition(AssetId))
			{
				if (!AssetDef->bRefundOnDemolish) return;
			}
		}
	}
	GrantItem(PC, ItemTag, 1);
}

TArray<FHB_InventoryBackpackEntry> FHB_DemoStatefulAdapter::EnumerateOwnedBuildingAssets(APlayerController* PC) const
{
	TArray<FHB_InventoryBackpackEntry> Entries;
	UHB_BuildAssetRegistry* Registry = UHB_BuildAssetRegistry::Get(PC);
	if (!Registry) return Entries;

	const FPlayerStateEntry& Entry = ResolveEntryConst(PC);
	for (const auto& Pair : Entry.ItemCounts)
	{
		if (Pair.Value <= 0) continue;
		if (UBuildingAssetDefinition* Def = Registry->FindDefinitionByItemTag(Pair.Key))
		{
			FHB_InventoryBackpackEntry OutEntry;
			OutEntry.AssetDefinition = Def;
			OutEntry.Quantity = Pair.Value;
			Entries.Add(OutEntry);
		}
	}
	return Entries;
}

bool FHB_DemoStatefulAdapter::HasTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money) const
{
	if (Money < 0) return false;
	const FPlayerStateEntry& Entry = ResolveEntryConst(PC);
	if (Entry.PlayerMoney < Money) return false;

	TMap<FGameplayTag, int32> Aggregated;
	if (!AggregateTemplateRequirements(Requirements, Aggregated)) return false;

	for (const TPair<FGameplayTag, int32>& Pair : Aggregated)
	{
		if (Entry.ItemCounts.FindRef(Pair.Key) < Pair.Value) return false;
	}
	return true;
}

bool FHB_DemoStatefulAdapter::ConsumeTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money)
{
	if (Money < 0) return false;

	TMap<FGameplayTag, int32> Aggregated;
	if (!AggregateTemplateRequirements(Requirements, Aggregated)) return false;

	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	if (Entry.PlayerMoney < Money) return false;
	for (const TPair<FGameplayTag, int32>& Pair : Aggregated)
	{
		if (Entry.ItemCounts.FindRef(Pair.Key) < Pair.Value) return false;
	}

	// Transactional snapshot so any unexpected underflow rolls back cleanly.
	const int32 PrevMoney = Entry.PlayerMoney;
	const TMap<FGameplayTag, int32> PrevItems = Entry.ItemCounts;

	Entry.PlayerMoney -= Money;
	for (const TPair<FGameplayTag, int32>& Pair : Aggregated)
	{
		const int32 Current = Entry.ItemCounts.FindRef(Pair.Key);
		if (Current < Pair.Value)
		{
			Entry.PlayerMoney = PrevMoney;
			Entry.ItemCounts = PrevItems;
			return false;
		}
		const int32 NewCount = Current - Pair.Value;
		if (NewCount > 0) Entry.ItemCounts.Add(Pair.Key, NewCount);
		else Entry.ItemCounts.Remove(Pair.Key);
	}

	Entry.OnMoneyChangedDelegate.Broadcast();
	if (&Entry != &DefaultEntry) DefaultEntry.OnMoneyChangedDelegate.Broadcast();
	NotifyInventoryChanged(PC);
	return true;
}

bool FHB_DemoStatefulAdapter::RefundTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money, float RefundRatio)
{
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	if (Entry.bSimulateInventoryFull) return false;

	const float Ratio = FMath::Clamp(RefundRatio, 0.0f, 1.0f);
	const int32 SafeMoney = FMath::Max(0, Money);

	TMap<FGameplayTag, int32> Aggregated;
	if (!AggregateTemplateRequirements(Requirements, Aggregated)) return false;

	TMap<FGameplayTag, int32> RefundItems;
	for (const TPair<FGameplayTag, int32>& Pair : Aggregated)
	{
		const int32 RefundCount = FMath::FloorToInt(static_cast<float>(Pair.Value) * Ratio);
		if (RefundCount > 0) RefundItems.Add(Pair.Key, RefundCount);
	}

	if (!CanAddItems(PC, RefundItems)) return false;

	Entry.PlayerMoney += FMath::FloorToInt(static_cast<float>(SafeMoney) * Ratio);
	for (const TPair<FGameplayTag, int32>& Pair : RefundItems)
	{
		Entry.ItemCounts.FindOrAdd(Pair.Key) += Pair.Value;
	}

	Entry.OnMoneyChangedDelegate.Broadcast();
	if (&Entry != &DefaultEntry) DefaultEntry.OnMoneyChangedDelegate.Broadcast();
	NotifyInventoryChanged(PC);
	return true;
}

int32 FHB_DemoStatefulAdapter::GetPlayerMoney(APlayerController* PC) const
{
	return ResolveEntryConst(PC).PlayerMoney;
}

FDelegateHandle FHB_DemoStatefulAdapter::BindOnInventoryChanged(APlayerController* PC, const FSimpleDelegate& Callback)
{
	return ResolveEntryMutable(PC).OnInventoryChangedDelegate.Add(Callback);
}

void FHB_DemoStatefulAdapter::UnbindOnInventoryChanged(APlayerController* PC, FDelegateHandle Handle)
{
	if (!Handle.IsValid()) return;
	if (!IsValid(PC))
	{
		DefaultEntry.OnInventoryChangedDelegate.Remove(Handle);
		return;
	}
	if (FPlayerStateEntry* Found = PlayerEntries.Find(TWeakObjectPtr<APlayerController>(PC)))
	{
		Found->OnInventoryChangedDelegate.Remove(Handle);
	}
}

FDelegateHandle FHB_DemoStatefulAdapter::BindOnMoneyChanged(APlayerController* PC, const FSimpleDelegate& Callback)
{
	return ResolveEntryMutable(PC).OnMoneyChangedDelegate.Add(Callback);
}

void FHB_DemoStatefulAdapter::UnbindOnMoneyChanged(APlayerController* PC, FDelegateHandle Handle)
{
	if (!Handle.IsValid()) return;
	if (!IsValid(PC))
	{
		DefaultEntry.OnMoneyChangedDelegate.Remove(Handle);
		return;
	}
	if (FPlayerStateEntry* Found = PlayerEntries.Find(TWeakObjectPtr<APlayerController>(PC)))
	{
		Found->OnMoneyChangedDelegate.Remove(Handle);
	}
}

bool FHB_DemoStatefulAdapter::ResolveFertilizerItem(APlayerController* PC, const FGameplayTag& InHeldItemTag, FGameplayTag& OutFertilizerTypeTag, int32& OutDurationDays) const
{
	(void)PC;
	if (!InHeldItemTag.IsValid()) return false;
	if (const TPair<FGameplayTag, int32>* Found = FertilizerItemMap.Find(InHeldItemTag))
	{
		OutFertilizerTypeTag = Found->Key;
		OutDurationDays = Found->Value;
		return true;
	}
	return false;
}

FGameplayTag FHB_DemoStatefulAdapter::GetPlayerHeldItemTag(APlayerController* PC) const
{
	return ResolveEntryConst(PC).HeldItemTag;
}

void FHB_DemoStatefulAdapter::SetPromptSuppression(APlayerController* PC, FName SourceName, bool bSuppressed)
{
	(void)PC;
	(void)SourceName;
	(void)bSuppressed;
}

void FHB_DemoStatefulAdapter::NotifyItemPickedUp(APlayerController* PC, const FGameplayTag& ItemTag)
{
	if (!ItemTag.IsValid()) return;

	bool bIsSeedItem = (ItemTag == HB_DemoTags::Seed::Carrot.GetTag()
		|| ItemTag == HB_DemoTags::Seed::Blueberry.GetTag()
		|| ItemTag == HB_DemoTags::Seed::AppleSapling.GetTag()
		|| ItemTag == HB_DemoTags::Seed::Pumpkin.GetTag());

	if (!bIsSeedItem && IsValid(PC))
	{
		if (const UWorld* World = PC->GetWorld())
		{
			if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				bIsSeedItem = (FarmSub->GetPlantDefinitionBySeedTag(ItemTag) != nullptr);
			}
		}
	}

	if (bIsSeedItem)
	{
		SetHeldItemTag(ItemTag, PC);
	}
}

void FHB_DemoStatefulAdapter::SetHeldItemTag(const FGameplayTag& NewTag, APlayerController* PC)
{
	ResolveEntryMutable(PC).HeldItemTag = NewTag;
	NotifyStateMutated(PC);
}

FGameplayTag FHB_DemoStatefulAdapter::GetHeldItemTag(APlayerController* PC) const
{
	return ResolveEntryConst(PC).HeldItemTag;
}

void FHB_DemoStatefulAdapter::SetPlayerMoney(int32 NewMoney, APlayerController* PC)
{
	ResolveEntryMutable(PC).PlayerMoney = FMath::Max(0, NewMoney);
	NotifyMoneyChanged(PC);
}

void FHB_DemoStatefulAdapter::AddPlayerMoney(int32 DeltaMoney, APlayerController* PC)
{
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	Entry.PlayerMoney = FMath::Max(0, Entry.PlayerMoney + DeltaMoney);
	NotifyMoneyChanged(PC);
}

bool FHB_DemoStatefulAdapter::SpendPlayerMoney(int32 Amount, APlayerController* PC)
{
	if (Amount <= 0) return true;
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	if (Entry.PlayerMoney < Amount) return false;
	Entry.PlayerMoney -= Amount;
	NotifyMoneyChanged(PC);
	return true;
}

void FHB_DemoStatefulAdapter::SetSimulateInventoryFull(bool bInFull, APlayerController* PC)
{
	ResolveEntryMutable(PC).bSimulateInventoryFull = bInFull;
	NotifyStateMutated(PC);
}

bool FHB_DemoStatefulAdapter::IsSimulatingInventoryFull(APlayerController* PC) const
{
	return ResolveEntryConst(PC).bSimulateInventoryFull;
}

void FHB_DemoStatefulAdapter::SetSimulateRestrictedCapacity(bool bInRestricted, int32 InMaxGrantSlots, APlayerController* PC)
{
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	Entry.bSimulateRestrictedCapacity = bInRestricted;
	Entry.RestrictedCapacityMaxSlots = FMath::Max(0, InMaxGrantSlots);
	NotifyStateMutated(PC);
}

bool FHB_DemoStatefulAdapter::IsSimulatingRestrictedCapacity(APlayerController* PC) const
{
	return ResolveEntryConst(PC).bSimulateRestrictedCapacity;
}

int32 FHB_DemoStatefulAdapter::GetRestrictedCapacityMaxSlots(APlayerController* PC) const
{
	return ResolveEntryConst(PC).RestrictedCapacityMaxSlots;
}

void FHB_DemoStatefulAdapter::SetItemCount(const FGameplayTag& ItemTag, int32 Count, APlayerController* PC)
{
	if (!ItemTag.IsValid()) return;
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	if (Count > 0)
	{
		Entry.ItemCounts.Add(ItemTag, Count);
	}
	else
	{
		Entry.ItemCounts.Remove(ItemTag);
	}
	NotifyInventoryChanged(PC);
}

int32 FHB_DemoStatefulAdapter::GetItemCount(const FGameplayTag& ItemTag, APlayerController* PC) const
{
	return ResolveEntryConst(PC).ItemCounts.FindRef(ItemTag);
}

const TMap<FGameplayTag, int32>& FHB_DemoStatefulAdapter::GetAllItemCounts(APlayerController* PC) const
{
	return ResolveEntryConst(PC).ItemCounts;
}

void FHB_DemoStatefulAdapter::GiveAllBuildingMaterialsAndSeeds(int32 Amount, APlayerController* PC)
{
	if (Amount <= 0) return;
	PopulateInitialItems(ResolveEntryMutable(PC).ItemCounts, Amount);
	NotifyInventoryChanged(PC);
}

void FHB_DemoStatefulAdapter::ClearAllItems(APlayerController* PC)
{
	ResolveEntryMutable(PC).ItemCounts.Empty();
	NotifyInventoryChanged(PC);
}

void FHB_DemoStatefulAdapter::ExportPlayerSnapshot(
	APlayerController* PC,
	int32& OutMoney,
	FGameplayTag& OutHeldTag,
	bool& bOutSimFull,
	bool& bOutSimRestricted,
	int32& OutMaxSlots,
	TArray<FGameplayTag>& OutItemTags,
	TArray<int32>& OutItemCounts) const
{
	const FPlayerStateEntry& Entry = ResolveEntryConst(PC);
	OutMoney = Entry.PlayerMoney;
	OutHeldTag = Entry.HeldItemTag;
	bOutSimFull = Entry.bSimulateInventoryFull;
	bOutSimRestricted = Entry.bSimulateRestrictedCapacity;
	OutMaxSlots = Entry.RestrictedCapacityMaxSlots;

	OutItemTags.Reset(Entry.ItemCounts.Num());
	OutItemCounts.Reset(Entry.ItemCounts.Num());
	for (const auto& Pair : Entry.ItemCounts)
	{
		if (Pair.Key.IsValid() && Pair.Value > 0)
		{
			OutItemTags.Add(Pair.Key);
			OutItemCounts.Add(Pair.Value);
		}
	}
}

void FHB_DemoStatefulAdapter::ApplyClientSnapshot(
	APlayerController* PC,
	int32 InMoney,
	const FGameplayTag& InHeldTag,
	bool bInSimFull,
	bool bInSimRestricted,
	int32 InMaxSlots,
	const TArray<FGameplayTag>& InItemTags,
	const TArray<int32>& InItemCounts)
{
	TGuardValue<bool> SuppressGuard(bSuppressMutationBroadcast, true);
	FPlayerStateEntry& Entry = ResolveEntryMutable(PC);
	Entry.PlayerMoney = FMath::Max(0, InMoney);
	Entry.HeldItemTag = InHeldTag;
	Entry.bSimulateInventoryFull = bInSimFull;
	Entry.bSimulateRestrictedCapacity = bInSimRestricted;
	Entry.RestrictedCapacityMaxSlots = FMath::Max(0, InMaxSlots);

	Entry.ItemCounts.Empty(InItemTags.Num());
	const int32 Count = FMath::Min(InItemTags.Num(), InItemCounts.Num());
	for (int32 i = 0; i < Count; ++i)
	{
		if (InItemTags[i].IsValid() && InItemCounts[i] > 0)
		{
			Entry.ItemCounts.Add(InItemTags[i], InItemCounts[i]);
		}
	}

	Entry.OnMoneyChangedDelegate.Broadcast();
	Entry.OnInventoryChangedDelegate.Broadcast();
	if (IsValid(PC))
	{
		DefaultEntry.OnMoneyChangedDelegate.Broadcast();
		DefaultEntry.OnInventoryChangedDelegate.Broadcast();
	}
}

void FHB_DemoStatefulAdapter::NotifyInventoryChanged(APlayerController* PC)
{
	ResolveEntryMutable(PC).OnInventoryChangedDelegate.Broadcast();
	if (IsValid(PC)) DefaultEntry.OnInventoryChangedDelegate.Broadcast();
	NotifyStateMutated(PC);
}

void FHB_DemoStatefulAdapter::NotifyMoneyChanged(APlayerController* PC)
{
	ResolveEntryMutable(PC).OnMoneyChangedDelegate.Broadcast();
	if (IsValid(PC)) DefaultEntry.OnMoneyChangedDelegate.Broadcast();
	NotifyStateMutated(PC);
}

void FHB_DemoStatefulAdapter::NotifyStateMutated(APlayerController* PC)
{
	if (!bSuppressMutationBroadcast && IsValid(PC))
	{
		OnPlayerStateMutated.Broadcast(PC);
	}
}
