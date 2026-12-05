// Copyright @Xilan

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_InventoryBaseComponentInternal.h"
#include "Data/NI_InventoryItem.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemManifest.h"

using namespace NI_InventoryInternal;

bool UNI_InventoryBaseComponent::SetInventoryItemManifest(
	UNI_InventoryItem* Item, const FNI_ItemManifest& NewManifest)
{
	if (!HasInventoryAuthority() || !IsValid(Item) || !ContainsInventoryItem(Item) || !NewManifest.GetItemTypeTag().IsValid() || !IsValidSingleInstanceState(NewManifest, Item->GetTotalStackCount(), ResolveManifestMaxStackSize(NewManifest))) return false;

	Item->SetItemManifest(NewManifest);
	return NotifyInventoryItemManifestChanged(Item);
}

bool UNI_InventoryBaseComponent::SetInventoryItemFragment(
	UNI_InventoryItem* Item, const FGameplayTag& FragmentTag,
	const TInstancedStruct<FNI_ItemFragment>& NewFragment,
	bool bAddIfMissing)
{
	if (!HasInventoryAuthority() || !IsValid(Item) || !ContainsInventoryItem(Item) || !FragmentTag.IsValid()) return false;

	FNI_ItemManifest UpdatedManifest = Item->GetItemManifest();
	if (!UpdatedManifest.SetFragmentByTag(FragmentTag, NewFragment, bAddIfMissing)) return false;
	if (!IsValidSingleInstanceState(UpdatedManifest, Item->GetTotalStackCount(), ResolveManifestMaxStackSize(UpdatedManifest))) return false;

	Item->SetItemManifest(UpdatedManifest);
	return NotifyInventoryItemManifestChanged(Item);
}

bool UNI_InventoryBaseComponent::RemoveInventoryItemFragment(
	UNI_InventoryItem* Item, const FGameplayTag& FragmentTag)
{
	if (!HasInventoryAuthority() || !IsValid(Item) || !ContainsInventoryItem(Item) || !FragmentTag.IsValid()) return false;

	FNI_ItemManifest UpdatedManifest = Item->GetItemManifest();
	if (!UpdatedManifest.RemoveFragmentByTag(FragmentTag)) return false;

	Item->SetItemManifest(UpdatedManifest);
	return NotifyInventoryItemManifestChanged(Item);
}

bool UNI_InventoryBaseComponent::NotifyInventoryItemManifestChanged(
	UNI_InventoryItem* Item)
{
	if (!HasInventoryAuthority() || !IsValid(Item) || !ContainsInventoryItem(Item) || !IsValidSingleInstanceState(Item->GetItemManifest(), Item->GetTotalStackCount(), Item->GetMaxStackSize())) return false;

	for (FNI_InventoryEntry& Entry : InventoryList.Entries)
	{
		if (Entry.Item == Item)
		{
			InventoryList.MarkItemDirty(Entry);
			break;
		}
	}
	IncrementServerRevision();
	RebuildItemCountCache();
	BroadcastSelectedHotbarItemChanged();
	BroadcastInventoryViewChanged();
	ForceInventoryReplicationUpdate(this);
	return true;
}

FNI_ItemUseResult UNI_InventoryBaseComponent::CommitEquippedItemUse(
	AActor* EquipmentOwner,
	FGameplayTag EquipmentSlotTag,
	bool bConsumeMagazine,
	bool bConsumePerUseDurability)
{
	FNI_ItemUseResult Result;
	if (!HasInventoryAuthority())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::NoAuthority;
		return Result;
	}
	if (!EquipmentSlotTag.IsValid() || (!bConsumeMagazine && !bConsumePerUseDurability))
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidAmount;
		return Result;
	}

	AActor* ResolvedTargetActor = nullptr;
	INI_EquipmentProviderInterface* EquipmentProvider =
		ResolveEquipmentProviderForActor(EquipmentOwner, ResolvedTargetActor);
	if (!EquipmentProvider || !IsValid(ResolvedTargetActor))
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidItem;
		return Result;
	}

	FNI_ItemManifest EquippedManifest;
	if (!EquipmentProvider->GetEquippedItemManifest(ResolvedTargetActor, EquipmentSlotTag, EquippedManifest) ||
		!EquippedManifest.GetItemTypeTag().IsValid())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidItem;
		return Result;
	}

	FNI_DurabilityFragment* Durability = EquippedManifest.GetMutableFragment<FNI_DurabilityFragment>();
	FNI_MagazineFragment* Magazine = EquippedManifest.GetMutableFragment<FNI_MagazineFragment>();

	int32 RequiredRounds = 0;
	if (bConsumeMagazine)
	{
		if (!Magazine)
		{
			Result.FailureReason = ENI_ItemStateFailureReason::MissingMagazine;
			return Result;
		}
		const int32 RoundsPerUse = Magazine->GetRoundsPerUse();
		if (RoundsPerUse <= 0)
		{
			Result.FailureReason = ENI_ItemStateFailureReason::InvalidAmount;
			return Result;
		}
		RequiredRounds = RoundsPerUse;
		if (Magazine->GetRoundsInMagazine() < RequiredRounds)
		{
			Result.FailureReason = ENI_ItemStateFailureReason::EmptyMagazine;
			return Result;
		}
	}

	float RequiredDurability = 0.0f;
	if (bConsumePerUseDurability)
	{
		if (!Durability)
		{
			Result.FailureReason = ENI_ItemStateFailureReason::MissingDurability;
			return Result;
		}
		if (Durability->GetConsumptionMode() != ENI_DurabilityConsumptionMode::PerUse)
		{
			Result.FailureReason = ENI_ItemStateFailureReason::WrongDurabilityMode;
			return Result;
		}
		if (Durability->IsDepleted())
		{
			Result.FailureReason = ENI_ItemStateFailureReason::Depleted;
			return Result;
		}
		RequiredDurability = Durability->GetDurabilityPerUse();
		if (!FMath::IsFinite(RequiredDurability) || RequiredDurability <= 0.0f)
		{
			Result.FailureReason = ENI_ItemStateFailureReason::InvalidAmount;
			return Result;
		}
		const FNI_ItemStateAndEquipmentFeatureConfig& StateCfg = UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment;
		const float DurabilityScale = StateCfg.bEnableDurabilityConsumption ? FMath::Max(0.0f, StateCfg.GlobalDurabilityLossScale) : 0.0f;
		RequiredDurability *= DurabilityScale;
		if (Durability->GetCurrentDurability() + KINDA_SMALL_NUMBER < RequiredDurability)
		{
			Result.FailureReason = ENI_ItemStateFailureReason::Depleted;
			return Result;
		}
	}

	const FNI_ItemStateAndEquipmentFeatureConfig& StateConfig = UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment;
	if (bConsumeMagazine)
	{
		const int32 EffectiveRounds = StateConfig.bEnableMagazineAmmoConsumption ? RequiredRounds : 0;
		Result.RoundsConsumed = EffectiveRounds;
		Magazine->SetRoundsInMagazine(Magazine->GetRoundsInMagazine() - EffectiveRounds);
		Result.RemainingRounds = Magazine->GetRoundsInMagazine();
	}
	if (bConsumePerUseDurability)
	{
		const float OldDurability = Durability->GetCurrentDurability();
		Durability->SetCurrentDurability(OldDurability - RequiredDurability);
		Result.RemainingDurability = Durability->GetCurrentDurability();
		Result.DurabilityConsumed = OldDurability - Result.RemainingDurability;
	}

	const bool bRemoveDepletedItem = bConsumePerUseDurability && Durability && Durability->IsDepleted() && Durability->ShouldRemoveWhenDepleted();
	if (bRemoveDepletedItem)
	{
		EquipmentProvider->UnequipItem(ResolvedTargetActor, EquipmentSlotTag);
		IncrementServerRevision();
		BroadcastInventoryViewChanged();
		ForceInventoryReplicationUpdate(this);
		Result.bSuccess = true;
		Result.bItemRemoved = true;
		Result.RemainingDurability = 0.0f;
		return Result;
	}

	const FNI_EquipmentOperationResult EquipOp = EquipmentProvider->EquipItem(ResolvedTargetActor, EquipmentSlotTag, EquippedManifest);
	if (!EquipOp.bSuccess)
	{
		Result.bSuccess = false;
		Result.FailureReason = ENI_ItemStateFailureReason::CommitFailed;
		return Result;
	}

	if (EquippedManifest.GetInstanceId().IsValid())
	{
		if (UNI_InventoryItem* MatchingItem = FindItemByInstanceId(EquippedManifest.GetInstanceId()))
		{
			MatchingItem->SetItemManifest(EquippedManifest);
			for (FNI_InventoryEntry& Entry : InventoryList.Entries)
			{
				if (Entry.Item == MatchingItem)
				{
					InventoryList.MarkItemDirty(Entry);
					break;
				}
			}
		}
	}

	IncrementServerRevision();
	BroadcastInventoryViewChanged();
	ForceInventoryReplicationUpdate(this);
	Result.bSuccess = true;
	Result.FailureReason = ENI_ItemStateFailureReason::None;
	return Result;
}

FNI_ItemReloadResult UNI_InventoryBaseComponent::ReloadEquippedItemMagazine(
	AActor* EquipmentOwner,
	FGameplayTag EquipmentSlotTag,
	int32 MaxRoundsToLoad)
{
	FNI_ItemReloadResult Result;
	if (!HasInventoryAuthority())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::NoAuthority;
		return Result;
	}
	if (!EquipmentSlotTag.IsValid() || MaxRoundsToLoad == 0)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidAmount;
		return Result;
	}

	AActor* ResolvedTargetActor = nullptr;
	INI_EquipmentProviderInterface* EquipmentProvider =
		ResolveEquipmentProviderForActor(EquipmentOwner, ResolvedTargetActor);
	if (!EquipmentProvider || !IsValid(ResolvedTargetActor))
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidItem;
		return Result;
	}

	FNI_ItemManifest EquippedManifest;
	if (!EquipmentProvider->GetEquippedItemManifest(ResolvedTargetActor, EquipmentSlotTag, EquippedManifest) ||
		!EquippedManifest.GetItemTypeTag().IsValid())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidItem;
		return Result;
	}

	FNI_MagazineFragment* Magazine = EquippedManifest.GetMutableFragment<FNI_MagazineFragment>();
	if (!Magazine)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::MissingMagazine;
		return Result;
	}

	Result.CurrentRounds = Magazine->GetRoundsInMagazine();
	const FGameplayTag AmmoItemTag = Magazine->GetAmmoItemTag();
	if (!AmmoItemTag.IsValid() || AmmoItemTag.MatchesTagExact(EquippedManifest.GetItemTypeTag()))
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidAmmoTag;
		return Result;
	}

	Result.RemainingReserveRounds = GetItemCountByTag(AmmoItemTag, ENI_InventoryTagMatch::Exact);
	const int32 MagazineRoom = Magazine->GetMagazineCapacity() - Magazine->GetRoundsInMagazine();
	if (MagazineRoom <= 0)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::MagazineFull;
		return Result;
	}
	if (Result.RemainingReserveRounds <= 0)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::NoReserveAmmo;
		return Result;
	}

	const int32 RequestedRounds = MaxRoundsToLoad < 0 ? MagazineRoom : FMath::Min(MaxRoundsToLoad, MagazineRoom);
	const int32 RoundsToLoad = FMath::Min(RequestedRounds, Result.RemainingReserveRounds);
	if (RoundsToLoad <= 0)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidAmount;
		return Result;
	}

	FScopedRevisionBatcher Batcher(this);
	const int32 OriginalRounds = Result.CurrentRounds;
	Magazine->SetRoundsInMagazine(OriginalRounds + RoundsToLoad);
	const FNI_EquipmentOperationResult EquipOp = EquipmentProvider->EquipItem(ResolvedTargetActor, EquipmentSlotTag, EquippedManifest);
	if (!EquipOp.bSuccess)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::CommitFailed;
		return Result;
	}

	const FNI_InventoryOperationResult RemoveAmmoResult = TryRemoveItemByTag(AmmoItemTag, RoundsToLoad, ENI_InventoryTagMatch::Exact);
	if (!RemoveAmmoResult.bSuccess)
	{
		EquippedManifest.GetMutableFragment<FNI_MagazineFragment>()->SetRoundsInMagazine(OriginalRounds);
		EquipmentProvider->EquipItem(ResolvedTargetActor, EquipmentSlotTag, EquippedManifest);
		Result.FailureReason = ENI_ItemStateFailureReason::CommitFailed;
		return Result;
	}

	if (EquippedManifest.GetInstanceId().IsValid())
	{
		if (UNI_InventoryItem* MatchingItem = FindItemByInstanceId(EquippedManifest.GetInstanceId()))
		{
			MatchingItem->SetItemManifest(EquippedManifest);
			for (FNI_InventoryEntry& Entry : InventoryList.Entries)
			{
				if (Entry.Item == MatchingItem)
				{
					InventoryList.MarkItemDirty(Entry);
					break;
				}
			}
		}
	}

	Batcher.Commit();
	Result.bSuccess = true;
	Result.FailureReason = ENI_ItemStateFailureReason::None;
	Result.RoundsLoaded = RoundsToLoad;
	Result.CurrentRounds = Magazine->GetRoundsInMagazine();
	Result.RemainingReserveRounds = GetItemCountByTag(AmmoItemTag, ENI_InventoryTagMatch::Exact);
	return Result;
}

FNI_ItemUseResult UNI_InventoryBaseComponent::ApplyEquippedItemDurabilityLoss(
	AActor* EquipmentOwner,
	FGameplayTag EquipmentSlotTag,
	float DurabilityLoss)
{
	FNI_ItemUseResult Result;
	if (!HasInventoryAuthority())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::NoAuthority;
		return Result;
	}
	if (!EquipmentSlotTag.IsValid() || !FMath::IsFinite(DurabilityLoss) || DurabilityLoss <= 0.0f)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidAmount;
		return Result;
	}

	AActor* ResolvedTargetActor = nullptr;
	INI_EquipmentProviderInterface* EquipmentProvider =
		ResolveEquipmentProviderForActor(EquipmentOwner, ResolvedTargetActor);
	if (!EquipmentProvider || !IsValid(ResolvedTargetActor))
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidItem;
		return Result;
	}

	FNI_ItemManifest EquippedManifest;
	if (!EquipmentProvider->GetEquippedItemManifest(ResolvedTargetActor, EquipmentSlotTag, EquippedManifest) ||
		!EquippedManifest.GetItemTypeTag().IsValid())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidItem;
		return Result;
	}

	FNI_DurabilityFragment* Durability = EquippedManifest.GetMutableFragment<FNI_DurabilityFragment>();
	if (!Durability)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::MissingDurability;
		return Result;
	}
	if (Durability->GetConsumptionMode() != ENI_DurabilityConsumptionMode::Manual)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::WrongDurabilityMode;
		return Result;
	}
	if (Durability->IsDepleted())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::Depleted;
		return Result;
	}

	const FNI_ItemStateAndEquipmentFeatureConfig& StateConfig = UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment;
	const float EffectiveLoss = StateConfig.bEnableDurabilityConsumption
		? DurabilityLoss * FMath::Max(0.0f, StateConfig.GlobalDurabilityLossScale)
		: 0.0f;
	const float OldDurability = Durability->GetCurrentDurability();
	Durability->SetCurrentDurability(OldDurability - EffectiveLoss);
	Result.RemainingDurability = Durability->GetCurrentDurability();
	Result.DurabilityConsumed = OldDurability - Result.RemainingDurability;

	if (Durability->IsDepleted() && Durability->ShouldRemoveWhenDepleted())
	{
		EquipmentProvider->UnequipItem(ResolvedTargetActor, EquipmentSlotTag);
		IncrementServerRevision();
		BroadcastInventoryViewChanged();
		ForceInventoryReplicationUpdate(this);
		Result.bSuccess = true;
		Result.bItemRemoved = true;
		Result.RemainingDurability = 0.0f;
		return Result;
	}

	const FNI_EquipmentOperationResult EquipOp = EquipmentProvider->EquipItem(ResolvedTargetActor, EquipmentSlotTag, EquippedManifest);
	if (!EquipOp.bSuccess)
	{
		Result.bSuccess = false;
		Result.FailureReason = ENI_ItemStateFailureReason::CommitFailed;
		return Result;
	}

	if (EquippedManifest.GetInstanceId().IsValid())
	{
		if (UNI_InventoryItem* MatchingItem = FindItemByInstanceId(EquippedManifest.GetInstanceId()))
		{
			MatchingItem->SetItemManifest(EquippedManifest);
			for (FNI_InventoryEntry& Entry : InventoryList.Entries)
			{
				if (Entry.Item == MatchingItem)
				{
					InventoryList.MarkItemDirty(Entry);
					break;
				}
			}
		}
	}

	IncrementServerRevision();
	BroadcastInventoryViewChanged();
	ForceInventoryReplicationUpdate(this);
	Result.bSuccess = true;
	Result.FailureReason = ENI_ItemStateFailureReason::None;
	return Result;
}

FNI_ItemUseResult UNI_InventoryBaseComponent::ConsumeEquippedItemDurabilityOverTime(
	AActor* EquipmentOwner,
	FGameplayTag EquipmentSlotTag,
	float DeltaSeconds)
{
	FNI_ItemUseResult Result;
	if (!HasInventoryAuthority())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::NoAuthority;
		return Result;
	}
	if (!EquipmentSlotTag.IsValid() || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.0f)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidAmount;
		return Result;
	}

	AActor* ResolvedTargetActor = nullptr;
	INI_EquipmentProviderInterface* EquipmentProvider =
		ResolveEquipmentProviderForActor(EquipmentOwner, ResolvedTargetActor);
	if (!EquipmentProvider || !IsValid(ResolvedTargetActor))
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidItem;
		return Result;
	}

	FNI_ItemManifest EquippedManifest;
	if (!EquipmentProvider->GetEquippedItemManifest(ResolvedTargetActor, EquipmentSlotTag, EquippedManifest) ||
		!EquippedManifest.GetItemTypeTag().IsValid())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidItem;
		return Result;
	}

	FNI_DurabilityFragment* Durability = EquippedManifest.GetMutableFragment<FNI_DurabilityFragment>();
	if (!Durability)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::MissingDurability;
		return Result;
	}
	if (Durability->GetConsumptionMode() != ENI_DurabilityConsumptionMode::OverTime)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::WrongDurabilityMode;
		return Result;
	}
	if (Durability->IsDepleted())
	{
		Result.FailureReason = ENI_ItemStateFailureReason::Depleted;
		return Result;
	}

	const float Rate = Durability->GetDurabilityPerSecond();
	const float Loss = Rate * DeltaSeconds;
	if (!FMath::IsFinite(Loss) || Loss <= 0.0f)
	{
		Result.FailureReason = ENI_ItemStateFailureReason::InvalidAmount;
		return Result;
	}

	const FNI_ItemStateAndEquipmentFeatureConfig& StateConfig = UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment;
	const float EffectiveLoss = StateConfig.bEnableDurabilityConsumption
		? Loss * FMath::Max(0.0f, StateConfig.GlobalDurabilityLossScale)
		: 0.0f;
	const float OldDurability = Durability->GetCurrentDurability();
	Durability->SetCurrentDurability(OldDurability - EffectiveLoss);
	Result.RemainingDurability = Durability->GetCurrentDurability();
	Result.DurabilityConsumed = OldDurability - Result.RemainingDurability;

	const bool bDepleted = Durability->IsDepleted();
	const bool bRemoveDepletedItem = bDepleted && Durability->ShouldRemoveWhenDepleted();
	if (bRemoveDepletedItem)
	{
		EquipmentProvider->UnequipItem(ResolvedTargetActor, EquipmentSlotTag);
		IncrementServerRevision();
		BroadcastInventoryViewChanged();
		ForceInventoryReplicationUpdate(this);
		Result.bSuccess = true;
		Result.bItemRemoved = true;
		Result.RemainingDurability = 0.0f;
		return Result;
	}

	const FNI_EquipmentOperationResult EquipOp = EquipmentProvider->EquipItem(ResolvedTargetActor, EquipmentSlotTag, EquippedManifest);
	if (!EquipOp.bSuccess)
	{
		Result.bSuccess = false;
		Result.FailureReason = ENI_ItemStateFailureReason::CommitFailed;
		return Result;
	}

	// P1-15: 按量化步长节流高频 OverTime 耐久磨损的 Revision / View / NetUpdate 刷新
	const int32 OldStep = FMath::FloorToInt(OldDurability * 2.0f);
	const int32 NewStep = FMath::FloorToInt(Result.RemainingDurability * 2.0f);
	if (bDepleted || OldStep != NewStep)
	{
		IncrementServerRevision();
		BroadcastInventoryViewChanged();
		ForceInventoryReplicationUpdate(this);
	}

	Result.bSuccess = true;
	Result.FailureReason = ENI_ItemStateFailureReason::None;
	return Result;
}

FNI_ItemUseResult UNI_InventoryBaseComponent::CommitItemUses(
	UNI_InventoryItem* Item, int32 UseCount, bool bConsumeMagazine,
	bool bConsumePerUseDurability)
{
	if (!HasInventoryAuthority()) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::NoAuthority);
	const ENI_ItemStateFailureReason TargetFailure = ValidateItemStateTarget(this, Item);
	if (TargetFailure != ENI_ItemStateFailureReason::None) return MakeItemUseResultSnapshot(Item, TargetFailure);
	if (UseCount <= 0 || (!bConsumeMagazine && !bConsumePerUseDurability)) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::InvalidAmount);

	FNI_ItemManifest UpdatedManifest = Item->GetItemManifest();
	FNI_DurabilityFragment* Durability = UpdatedManifest.GetMutableFragment<FNI_DurabilityFragment>();
	FNI_MagazineFragment* Magazine = UpdatedManifest.GetMutableFragment<FNI_MagazineFragment>();

	int32 RequiredRounds = 0;
	if (bConsumeMagazine)
	{
		if (!Magazine) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::MissingMagazine);
		const int32 RoundsPerUse = Magazine->GetRoundsPerUse();
		if (RoundsPerUse <= 0 || UseCount > MAX_int32 / RoundsPerUse) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::InvalidAmount);
		RequiredRounds = UseCount * RoundsPerUse;
		if (Magazine->GetRoundsInMagazine() < RequiredRounds) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::EmptyMagazine);
	}

	float RequiredDurability = 0.0f;
	if (bConsumePerUseDurability)
	{
		if (!Durability) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::MissingDurability);
		if (Durability->GetConsumptionMode() != ENI_DurabilityConsumptionMode::PerUse) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::WrongDurabilityMode);
		if (Durability->IsDepleted()) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::Depleted);
		const float DurabilityPerUse = Durability->GetDurabilityPerUse();
		RequiredDurability = DurabilityPerUse * static_cast<float>(UseCount);
		if (!FMath::IsFinite(RequiredDurability) || RequiredDurability <= 0.0f) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::InvalidAmount);
		const FNI_ItemStateAndEquipmentFeatureConfig& StateCfg = UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment;
		const float DurabilityScale = StateCfg.bEnableDurabilityConsumption ? FMath::Max(0.0f, StateCfg.GlobalDurabilityLossScale) : 0.0f;
		RequiredDurability *= DurabilityScale;
		if (Durability->GetCurrentDurability() + KINDA_SMALL_NUMBER < RequiredDurability) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::Depleted);
	}

	const FNI_ItemStateAndEquipmentFeatureConfig& StateConfig = UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment;
	FNI_ItemUseResult Result = MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::None);
	if (bConsumeMagazine)
	{
		const int32 EffectiveRounds = StateConfig.bEnableMagazineAmmoConsumption ? RequiredRounds : 0;
		Result.RoundsConsumed = EffectiveRounds;
		Magazine->SetRoundsInMagazine(Magazine->GetRoundsInMagazine() - EffectiveRounds);
		Result.RemainingRounds = Magazine->GetRoundsInMagazine();
	}
	if (bConsumePerUseDurability)
	{
		const float OldDurability = Durability->GetCurrentDurability();
		Durability->SetCurrentDurability(OldDurability - RequiredDurability);
		Result.RemainingDurability = Durability->GetCurrentDurability();
		Result.DurabilityConsumed = OldDurability - Result.RemainingDurability;
	}

	const bool bRemoveDepletedItem = bConsumePerUseDurability && Durability &&
		Durability->IsDepleted() && Durability->ShouldRemoveWhenDepleted();
	if (bRemoveDepletedItem)
	{
		const FNI_InventoryOperationResult RemoveResult = TryRemoveItemInstanceStack(Item, 1);
		if (!RemoveResult.bSuccess) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::CommitFailed);
		Result.bSuccess = true;
		Result.bItemRemoved = true;
		Result.RemainingDurability = 0.0f;
		return Result;
	}

	if (!SetInventoryItemManifest(Item, UpdatedManifest)) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::CommitFailed);
	Result.bSuccess = true;
	return Result;
}

FNI_ItemUseResult UNI_InventoryBaseComponent::CommitItemUse(
	UNI_InventoryItem* Item, bool bConsumeMagazine,
	bool bConsumePerUseDurability)
{
	return CommitItemUses(Item, 1, bConsumeMagazine, bConsumePerUseDurability);
}

FNI_ItemUseWithAutoReloadResult UNI_InventoryBaseComponent::CommitItemUseWithAutoReload(
	UNI_InventoryItem* Item, bool bConsumePerUseDurability)
{
	FNI_ItemUseWithAutoReloadResult Result;
	Result.UseResult = CommitItemUse(Item, true, bConsumePerUseDurability);
	if (!Result.UseResult.bSuccess &&
		Result.UseResult.FailureReason == ENI_ItemStateFailureReason::EmptyMagazine)
	{
		Result.bAutoReloadAttempted = true;
		Result.ReloadResult = ReloadItemMagazine(Item);
	}
	return Result;
}

FNI_ItemUseResult UNI_InventoryBaseComponent::ApplyItemDurabilityLoss(
	UNI_InventoryItem* Item, float DurabilityLoss)
{
	if (!HasInventoryAuthority()) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::NoAuthority);
	const ENI_ItemStateFailureReason TargetFailure = ValidateItemStateTarget(this, Item);
	if (TargetFailure != ENI_ItemStateFailureReason::None) return MakeItemUseResultSnapshot(Item, TargetFailure);
	if (!FMath::IsFinite(DurabilityLoss) || DurabilityLoss <= 0.0f) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::InvalidAmount);

	FNI_ItemManifest UpdatedManifest = Item->GetItemManifest();
	FNI_DurabilityFragment* Durability = UpdatedManifest.GetMutableFragment<FNI_DurabilityFragment>();
	if (!Durability) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::MissingDurability);
	if (Durability->GetConsumptionMode() != ENI_DurabilityConsumptionMode::Manual) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::WrongDurabilityMode);
	if (Durability->IsDepleted()) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::Depleted);

	FNI_ItemUseResult Result = MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::None);
	const FNI_ItemStateAndEquipmentFeatureConfig& StateConfig = UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment;
	const float EffectiveLoss = StateConfig.bEnableDurabilityConsumption
		? DurabilityLoss * FMath::Max(0.0f, StateConfig.GlobalDurabilityLossScale)
		: 0.0f;
	const float OldDurability = Durability->GetCurrentDurability();
	Durability->SetCurrentDurability(OldDurability - EffectiveLoss);
	Result.RemainingDurability = Durability->GetCurrentDurability();
	Result.DurabilityConsumed = OldDurability - Result.RemainingDurability;

	if (Durability->IsDepleted() && Durability->ShouldRemoveWhenDepleted())
	{
		const FNI_InventoryOperationResult RemoveResult = TryRemoveItemInstanceStack(Item, 1);
		if (!RemoveResult.bSuccess) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::CommitFailed);
		Result.bSuccess = true;
		Result.bItemRemoved = true;
		Result.RemainingDurability = 0.0f;
		return Result;
	}

	if (!SetInventoryItemManifest(Item, UpdatedManifest)) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::CommitFailed);
	Result.bSuccess = true;
	return Result;
}

FNI_ItemUseResult UNI_InventoryBaseComponent::ConsumeItemDurabilityOverTime(
	UNI_InventoryItem* Item, float DeltaSeconds)
{
	if (!HasInventoryAuthority()) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::NoAuthority);
	const ENI_ItemStateFailureReason TargetFailure = ValidateItemStateTarget(this, Item);
	if (TargetFailure != ENI_ItemStateFailureReason::None) return MakeItemUseResultSnapshot(Item, TargetFailure);
	if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.0f) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::InvalidAmount);

	FNI_ItemManifest& LiveManifest = Item->GetItemManifestMutable();
	FNI_DurabilityFragment* Durability = LiveManifest.GetMutableFragment<FNI_DurabilityFragment>();
	if (!Durability) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::MissingDurability);
	if (Durability->GetConsumptionMode() != ENI_DurabilityConsumptionMode::OverTime) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::WrongDurabilityMode);
	if (Durability->IsDepleted()) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::Depleted);

	const float DurabilityLoss = Durability->GetDurabilityPerSecond() * DeltaSeconds;
	if (!FMath::IsFinite(DurabilityLoss) || DurabilityLoss <= 0.0f) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::InvalidAmount);

	FNI_ItemUseResult Result = MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::None);
	const FNI_ItemStateAndEquipmentFeatureConfig& StateConfig = UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment;
	const float EffectiveLoss = StateConfig.bEnableDurabilityConsumption
		? DurabilityLoss * FMath::Max(0.0f, StateConfig.GlobalDurabilityLossScale)
		: 0.0f;
	const float OldDurability = Durability->GetCurrentDurability();
	Durability->SetCurrentDurability(OldDurability - EffectiveLoss);
	Result.RemainingDurability = Durability->GetCurrentDurability();
	Result.DurabilityConsumed = OldDurability - Result.RemainingDurability;

	const bool bDepleted = Durability->IsDepleted();
	if (bDepleted && Durability->ShouldRemoveWhenDepleted())
	{
		const FNI_InventoryOperationResult RemoveResult = TryRemoveItemInstanceStack(Item, 1);
		if (!RemoveResult.bSuccess) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::CommitFailed);
		Result.bSuccess = true;
		Result.bItemRemoved = true;
		Result.RemainingDurability = 0.0f;
		return Result;
	}

	// P1-15: 仅在量化耐久步进（0.5 单位）或耗尽时触发全量 Manifest 复制刷新，避免 60Hz 广播风暴
	const int32 OldStep = FMath::FloorToInt(OldDurability * 2.0f);
	const int32 NewStep = FMath::FloorToInt(Result.RemainingDurability * 2.0f);
	if (bDepleted || OldStep != NewStep)
	{
		if (!NotifyInventoryItemManifestChanged(Item)) return MakeItemUseResultSnapshot(Item, ENI_ItemStateFailureReason::CommitFailed);
	}

	Result.bSuccess = true;
	return Result;
}

FNI_ItemReloadResult UNI_InventoryBaseComponent::ReloadItemMagazine(
	UNI_InventoryItem* Item, int32 MaxRoundsToLoad)
{
	FNI_ItemReloadResult Result;
	auto FinishFailure = [&Result](ENI_ItemStateFailureReason FailureReason) -> FNI_ItemReloadResult
	{
		Result.FailureReason = FailureReason;
		Result.bSuccess = false;
		return Result;
	};

	if (!HasInventoryAuthority()) return FinishFailure(ENI_ItemStateFailureReason::NoAuthority);
	const ENI_ItemStateFailureReason TargetFailure = ValidateItemStateTarget(this, Item);
	if (TargetFailure != ENI_ItemStateFailureReason::None) return FinishFailure(TargetFailure);

	FNI_ItemManifest UpdatedManifest = Item->GetItemManifest();
	FNI_MagazineFragment* Magazine = UpdatedManifest.GetMutableFragment<FNI_MagazineFragment>();
	if (!Magazine) return FinishFailure(ENI_ItemStateFailureReason::MissingMagazine);

	Result.CurrentRounds = Magazine->GetRoundsInMagazine();
	const FGameplayTag AmmoItemTag = Magazine->GetAmmoItemTag();
	if (!AmmoItemTag.IsValid() || AmmoItemTag.MatchesTagExact(Item->GetItemTypeTag())) return FinishFailure(ENI_ItemStateFailureReason::InvalidAmmoTag);

	Result.RemainingReserveRounds = GetItemCountByTag(AmmoItemTag, ENI_InventoryTagMatch::Exact);
	if (MaxRoundsToLoad == 0) return FinishFailure(ENI_ItemStateFailureReason::InvalidAmount);

	const int32 MagazineRoom = Magazine->GetMagazineCapacity() - Magazine->GetRoundsInMagazine();
	if (MagazineRoom <= 0) return FinishFailure(ENI_ItemStateFailureReason::MagazineFull);
	if (Result.RemainingReserveRounds <= 0) return FinishFailure(ENI_ItemStateFailureReason::NoReserveAmmo);

	const int32 RequestedRounds = MaxRoundsToLoad < 0 ? MagazineRoom : FMath::Min(MaxRoundsToLoad, MagazineRoom);
	const int32 RoundsToLoad = FMath::Min(RequestedRounds, Result.RemainingReserveRounds);
	if (RoundsToLoad <= 0) return FinishFailure(ENI_ItemStateFailureReason::InvalidAmount);

	FScopedRevisionBatcher Batcher(this);
	const int32 OriginalRounds = Result.CurrentRounds;
	Magazine->SetRoundsInMagazine(OriginalRounds + RoundsToLoad);
	if (!SetInventoryItemManifest(Item, UpdatedManifest)) return FinishFailure(ENI_ItemStateFailureReason::CommitFailed);

	const FNI_InventoryOperationResult RemoveAmmoResult = TryRemoveItemByTag(AmmoItemTag, RoundsToLoad, ENI_InventoryTagMatch::Exact);
	if (!RemoveAmmoResult.bSuccess)
	{
		UpdatedManifest.GetMutableFragment<FNI_MagazineFragment>()->SetRoundsInMagazine(OriginalRounds);
		SetInventoryItemManifest(Item, UpdatedManifest);
		return FinishFailure(ENI_ItemStateFailureReason::CommitFailed);
	}

	Batcher.Commit();
	Result.bSuccess = true;
	Result.FailureReason = ENI_ItemStateFailureReason::None;
	Result.RoundsLoaded = RoundsToLoad;
	Result.CurrentRounds = Magazine->GetRoundsInMagazine();
	Result.RemainingReserveRounds = GetItemCountByTag(AmmoItemTag, ENI_InventoryTagMatch::Exact);
	return Result;
}
