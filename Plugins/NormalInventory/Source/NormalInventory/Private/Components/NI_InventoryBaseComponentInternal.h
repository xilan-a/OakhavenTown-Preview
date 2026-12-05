// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Data/NI_InventoryItem.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemManifest.h"

namespace NI_InventoryInternal
{
inline int32 SaturatingAddInt32(int32 A, int32 B)
{
	return static_cast<int32>(FMath::Clamp<int64>(static_cast<int64>(A) + static_cast<int64>(B), 0, MAX_int32));
}

inline const AActor* ResolveViewerDropSpawnOrigin(
	const UNI_InventoryBaseComponent* ViewerInventory,
	const UNI_InventoryBaseComponent* SourceInventory)
{
	if (IsValid(ViewerInventory))
	{
		if (const APlayerController* PC = Cast<APlayerController>(ViewerInventory->GetOwner()))
		{
			if (APawn* Pawn = PC->GetPawn()) return Pawn;
			if (SourceInventory != ViewerInventory && IsValid(SourceInventory)) return SourceInventory->GetOwner();
			return nullptr;
		}
		if (const AActor* ViewerOwner = ViewerInventory->GetOwner()) return ViewerOwner;
	}
	if (IsValid(SourceInventory))
	{
		if (const APlayerController* SourcePC = Cast<APlayerController>(SourceInventory->GetOwner())) return SourcePC->GetPawn();
		return SourceInventory->GetOwner();
	}
	return nullptr;
}

inline bool RequiresSingleInstanceStack(const FNI_ItemManifest& Manifest)
{
	return Manifest.RequiresSingleInstanceStack();
}

inline bool HasPerInstanceItemState(const FNI_ItemManifest& Manifest)
{
	for (const TInstancedStruct<FNI_ItemFragment>& Frag : Manifest.GetFragments())
	{
		if (!Frag.IsValid()) continue;
		if (const FNI_ItemFragment* FragmentPtr = Frag.GetPtr<FNI_ItemFragment>())
		{
			if (FragmentPtr->HasMutableInstanceState()) return true;
		}
	}
	return false;
}

inline bool IsValidSingleInstanceState(
	const FNI_ItemManifest& Manifest, int32 StackCount, int32 MaxStackSize)
{
	return !RequiresSingleInstanceStack(Manifest) || (StackCount == 1 && MaxStackSize == 1);
}

inline bool HasValidPerInstanceMaxStack(
	const FNI_ItemManifest& Manifest, int32 MaxStackSize)
{
	return !RequiresSingleInstanceStack(Manifest) || MaxStackSize == 1;
}

inline int32 ResolveManifestMaxStackSize(const FNI_ItemManifest& Manifest)
{
	const FNI_StackableFragment* Stackable = Manifest.GetFragment<FNI_StackableFragment>();
	return Stackable ? Stackable->GetMaxStackSize() : 1;
}

inline FNI_ItemUseResult MakeItemUseResultSnapshot(
	const UNI_InventoryItem* Item, ENI_ItemStateFailureReason FailureReason)
{
	FNI_ItemUseResult Result;
	Result.FailureReason = FailureReason;
	if (!IsValid(Item)) return Result;

	const FNI_ItemManifest& Manifest = Item->GetItemManifest();
	if (const FNI_DurabilityFragment* Durability = Manifest.GetFragment<FNI_DurabilityFragment>())
	{
		Result.RemainingDurability = Durability->GetCurrentDurability();
	}
	if (const FNI_MagazineFragment* Magazine = Manifest.GetFragment<FNI_MagazineFragment>())
	{
		Result.RemainingRounds = Magazine->GetRoundsInMagazine();
	}
	return Result;
}

inline ENI_ItemStateFailureReason ValidateItemStateTarget(
	const UNI_InventoryBaseComponent* Inventory, const UNI_InventoryItem* Item)
{
	if (!IsValid(Inventory) || Inventory->GetStorageMode() != ENI_InventoryStorageMode::Itemized) return ENI_ItemStateFailureReason::RequiresItemizedInventory;
	if (!IsValid(Item) || !Inventory->ContainsInventoryItem(Item)) return ENI_ItemStateFailureReason::InvalidItem;
	if (Item->GetTotalStackCount() != 1 || Item->GetMaxStackSize() != 1) return ENI_ItemStateFailureReason::MustBeSingleInstance;
	return ENI_ItemStateFailureReason::None;
}

inline void SetInteractionPromptSuppressedForInventoryMenu(
	APlayerController* ViewerController, FName Source, bool bSuppressed)
{
	if (Source.IsNone()) return;

	const APawn* Pawn = IsValid(ViewerController) ? ViewerController->GetPawn() : nullptr;
	if (!IsValid(Pawn) || !Pawn->IsLocallyControlled()) return;

	UNI_InventoryBaseComponent::OnInventoryPromptSuppressionRequested().Broadcast(
		ViewerController, Source, bSuppressed);
}

inline int32 ResolveRequiredSlotCount(const FNI_InventorySaveData& SaveData)
{
	int32 RequiredSlotCount = FMath::Max(1, SaveData.InventorySlotCount);
	for (const FNI_InventoryItemSaveData& SavedItem : SaveData.Items)
	{
		if (SavedItem.SlotIndex >= 0)
		{
			RequiredSlotCount = FMath::Max(RequiredSlotCount, SavedItem.SlotIndex + 1);
		}
	}
	return RequiredSlotCount;
}
} // namespace NI_InventoryInternal
