// Copyright @Xilan

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_InventoryBaseComponentInternal.h"
#include "Actors/NI_ItemBaseActor.h"
#include "Data/NI_InventoryItem.h"
#include "Data/NI_ItemDefinition.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Ports/NI_ItemUseHandlerInterface.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemManifest.h"

using namespace NI_InventoryInternal;

namespace
{
INI_ItemUseHandlerInterface* FindItemUseHandlerOnActor(AActor* CandidateActor)
{
	if (!IsValid(CandidateActor)) return nullptr;
	if (INI_ItemUseHandlerInterface* DirectHandler = Cast<INI_ItemUseHandlerInterface>(CandidateActor)) return DirectHandler;
	if (UActorComponent* HandlerComp = CandidateActor->FindComponentByInterface(UNI_ItemUseHandlerInterface::StaticClass()))
	{
		return Cast<INI_ItemUseHandlerInterface>(HandlerComp);
	}
	return nullptr;
}

INI_ItemUseHandlerInterface* ResolveItemUseHandler(AActor* OwnerActor, APlayerController* ConsumerPC)
{
	if (INI_ItemUseHandlerInterface* Handler = FindItemUseHandlerOnActor(OwnerActor)) return Handler;

	if (const AController* OwnerController = Cast<AController>(OwnerActor))
	{
		if (INI_ItemUseHandlerInterface* PawnHandler = FindItemUseHandlerOnActor(OwnerController->GetPawn())) return PawnHandler;
	}
	else if (const APawn* OwnerPawn = Cast<APawn>(OwnerActor))
	{
		if (INI_ItemUseHandlerInterface* ControllerHandler = FindItemUseHandlerOnActor(OwnerPawn->GetController())) return ControllerHandler;
	}

	if (IsValid(ConsumerPC) && ConsumerPC != OwnerActor)
	{
		if (INI_ItemUseHandlerInterface* PCHandler = FindItemUseHandlerOnActor(ConsumerPC)) return PCHandler;
		if (INI_ItemUseHandlerInterface* PawnHandler = FindItemUseHandlerOnActor(ConsumerPC->GetPawn())) return PawnHandler;
	}

	return nullptr;
}

bool ResolveSingleDirectionPrice(
	const UObject* WorldContextObject,
	const UNI_InventoryItem* Item,
	bool bBuyPrice,
	int32& OutRawPrice)
{
	OutRawPrice = 0;
	if (!IsValid(Item)) return false;

	const FNI_ItemManifest& Manifest = Item->GetItemManifest();
	const FGameplayTag DirectionTag = bBuyPrice
		? FragmentTags::BuyPriceFragment.GetTag()
		: FragmentTags::SellPriceFragment.GetTag();

	if (const FNI_PriceFragment* TaggedPrice = Manifest.GetFragmentByTag<FNI_PriceFragment>(DirectionTag))
	{
		OutRawPrice = FMath::Max(0, TaggedPrice->GetPrice());
		return true;
	}

	const TArray<const FNI_PriceFragment*> AllPriceFragments = Manifest.GetAllFragmentsOfType<FNI_PriceFragment>();
	for (const FNI_PriceFragment* PriceFrag : AllPriceFragments)
	{
		if (PriceFrag && !PriceFrag->GetFragmentTag().IsValid())
		{
			OutRawPrice = FMath::Max(0, PriceFrag->GetPrice());
			return true;
		}
	}

	const UNI_ItemDefinition* Definition = Item->GetItemDefinition();
	if (!IsValid(Definition) && IsValid(WorldContextObject))
	{
		Definition = UNI_ItemRegistrySubsystem::FindDefinition(WorldContextObject, Item->GetItemTypeTag());
	}
	if (IsValid(Definition))
	{
		OutRawPrice = FMath::Max(0, bBuyPrice ? Definition->GetBuyPrice() : Definition->GetSellPrice());
		return true;
	}

	return false;
}

bool AreCoOwnedInventories(
	const UNI_InventoryBaseComponent* CompA,
	const UNI_InventoryBaseComponent* CompB)
{
	if (!IsValid(CompA) || !IsValid(CompB)) return false;
	if (CompA == CompB) return true;

	const AActor* OwnerA = CompA->GetOwner();
	const AActor* OwnerB = CompB->GetOwner();
	if (IsValid(OwnerA) && OwnerA == OwnerB) return true;

	auto ResolveOwningPC = [](const AActor* Actor) -> const APlayerController*
	{
		if (const APlayerController* PC = Cast<APlayerController>(Actor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(Actor)) return Cast<APlayerController>(Pawn->GetController());
		return nullptr;
	};

	const APlayerController* PCA = ResolveOwningPC(OwnerA);
	const APlayerController* PCB = ResolveOwningPC(OwnerB);
	return IsValid(PCA) && PCA == PCB;
}
} // namespace

FNI_InventoryOperationResult UNI_InventoryBaseComponent::TransferItemsByTag(
	UNI_InventoryBaseComponent* TargetInventory, FGameplayTag ItemTag,
	int32 Quantity, ENI_InventoryTagMatch MatchMode)
{
	if (!HasInventoryAuthority()) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::NoAuthority);
	if (!IsValid(TargetInventory) || TargetInventory == this) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTarget);
	if (!ItemTag.IsValid()) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTag);
	if (Quantity <= 0) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidQuantity);
	if (GetItemCountByTag(ItemTag, MatchMode) < Quantity) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::NotEnoughItems);

	FScopedRevisionBatcher SourceBatcher(this);
	FScopedRevisionBatcher TargetBatcher(TargetInventory);

	if (StorageMode == ENI_InventoryStorageMode::Lightweight)
	{
		int32 RemainingToTransfer = Quantity;
		int32 TotalTransferred = 0;
		ENI_InventoryOperationFailureReason LastFailure = ENI_InventoryOperationFailureReason::NotEnoughItems;

		TArray<FNI_LightweightItemEntry> MatchingSnapshot;
		for (const FNI_LightweightItemEntry& Entry : LightweightItems)
		{
			if (Entry.Count > 0 && MatchesInventoryTag(Entry.ItemTag, ItemTag, MatchMode))
			{
				MatchingSnapshot.Add(Entry);
			}
		}

		for (const FNI_LightweightItemEntry& Entry : MatchingSnapshot)
		{
			if (RemainingToTransfer <= 0) break;

			const int32 DesiredCount = FMath::Min(RemainingToTransfer, Entry.Count);
			// 先写目标再扣源，杜绝源容器过滤器拒绝回写导致物品丢失 (P2-03)；兼容无 GameInstance 的独立测试世界
			FNI_InventoryOperationResult AddResult;
			if (TargetInventory->GetStorageMode() == ENI_InventoryStorageMode::Lightweight)
			{
				AddResult = TargetInventory->TryAddItemByTag(Entry.ItemTag, DesiredCount);
			}
			else if (const UNI_ItemDefinition* Definition = UNI_ItemRegistrySubsystem::FindDefinition(TargetInventory, Entry.ItemTag))
			{
				AddResult = TargetInventory->TryAddItemManifestAtomic(Definition->BuildManifest(DesiredCount));
			}
			else
			{
				FNI_ItemManifest FallbackManifest;
				FallbackManifest.SetItemTypeTag(Entry.ItemTag);
				FallbackManifest.EnsureValidInstanceId();
				FNI_StackableFragment StackFrag;
				StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
				StackFrag.SetMaxStackSize(FMath::Max(99, DesiredCount));
				StackFrag.SetStackCount(DesiredCount);
				FallbackManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));
				AddResult = TargetInventory->TryAddItemManifestAtomic(FallbackManifest);
			}

			if (AddResult.ChangedQuantity <= 0)
			{
				LastFailure = AddResult.FailureReason;
				continue;
			}

			const FNI_InventoryOperationResult RemoveResult =
				TryRemoveItemByTag(Entry.ItemTag, AddResult.ChangedQuantity, ENI_InventoryTagMatch::Exact);
			if (RemoveResult.ChangedQuantity < AddResult.ChangedQuantity)
			{
				const int32 ExcessAdded = AddResult.ChangedQuantity - RemoveResult.ChangedQuantity;
				const bool bPrevTargetSuppress = TargetInventory->bSuppressItemChangeEvents;
				TargetInventory->bSuppressItemChangeEvents = true;
				FScopedRevisionBatcher TargetRollbackBatcher(TargetInventory);
				TargetInventory->TryRemoveItemByTag(Entry.ItemTag, ExcessAdded, ENI_InventoryTagMatch::Exact);
				TargetRollbackBatcher.DiscardRevisionIncrement();
				TargetInventory->bSuppressItemChangeEvents = bPrevTargetSuppress;
			}

			TotalTransferred += RemoveResult.ChangedQuantity;
			RemainingToTransfer -= RemoveResult.ChangedQuantity;
		}

		if (TotalTransferred > 0)
		{
			SourceBatcher.Commit();
			TargetBatcher.Commit();
			return MakeOperationResult(ItemTag, Quantity, TotalTransferred, ENI_InventoryOperationFailureReason::None);
		}

		SourceBatcher.DiscardRevisionIncrement();
		TargetBatcher.DiscardRevisionIncrement();
		return MakeOperationResult(ItemTag, Quantity, 0, LastFailure);
	}

	TArray<UNI_InventoryItem*> MatchingItems;
	for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
	{
		if (IsValid(Entry.Item) && MatchesInventoryTag(Entry.Item->GetItemTypeTag(), ItemTag, MatchMode))
		{
			MatchingItems.Add(Entry.Item);
		}
	}

	if (MatchingItems.IsEmpty())
	{
		SourceBatcher.DiscardRevisionIncrement();
		TargetBatcher.DiscardRevisionIncrement();
		return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::NotEnoughItems);
	}

	int32 RemainingToTransfer = Quantity;
	int32 TotalTransferred = 0;
	ENI_InventoryOperationFailureReason LastFailure = ENI_InventoryOperationFailureReason::NoRoom;

	for (UNI_InventoryItem* SourceItem : MatchingItems)
	{
		if (RemainingToTransfer <= 0) break;
		if (!IsValid(SourceItem) || !ContainsInventoryItem(SourceItem)) continue;

		// 先刷盘便携容器再获取快照，确保袋内最新状态完整随物品转移 (P3-06)
		FlushPortableContainersForItem(SourceItem);

		const int32 CurrentStack = SourceItem->GetTotalStackCount();
		if (CurrentStack <= 0) continue;

		const int32 TakeCount = FMath::Min(RemainingToTransfer, CurrentStack);
		FNI_ItemManifest TransferManifest = SourceItem->GetItemManifestSnapshotWithStackCount();
		if (TakeCount < CurrentStack)
		{
			TransferManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
		}
		TransferManifest.SetTotalStackCount(TakeCount);

		FNI_InventoryOperationResult AddResult;
		if (TargetInventory->GetStorageMode() == ENI_InventoryStorageMode::Lightweight)
		{
			if (HasPerInstanceItemState(TransferManifest) || RequiresSingleInstanceStack(TransferManifest))
			{
				LastFailure = ENI_InventoryOperationFailureReason::StatefulItemRequiresItemized;
				continue;
			}
			AddResult = TargetInventory->AddLightweightItem(TransferManifest.GetItemTypeTag(), TakeCount);
		}
		else
		{
			const int32 MaxStackSize = FMath::Max(1, SourceItem->GetMaxStackSize());
			AddResult = TargetInventory->AddItemizedManifest(TransferManifest, TakeCount, MaxStackSize);
		}

		if (AddResult.ChangedQuantity <= 0)
		{
			LastFailure = AddResult.FailureReason;
			continue;
		}

		const int32 MovedCount = AddResult.ChangedQuantity;
		if (MovedCount >= CurrentStack)
		{
			FlushAndClosePortableContainersForItem(SourceItem);
			RemoveInventoryItem(SourceItem);
		}
		else
		{
			SetInventoryItemStackCount(SourceItem, CurrentStack - MovedCount, true);
		}

		TotalTransferred += MovedCount;
		RemainingToTransfer -= MovedCount;
	}

	if (TotalTransferred > 0)
	{
		SourceBatcher.Commit();
		TargetBatcher.Commit();
		ForceInventoryReplicationUpdate(this);
		ForceInventoryReplicationUpdate(TargetInventory);
		return MakeOperationResult(ItemTag, Quantity, TotalTransferred, ENI_InventoryOperationFailureReason::None);
	}

	SourceBatcher.DiscardRevisionIncrement();
	TargetBatcher.DiscardRevisionIncrement();
	return MakeOperationResult(ItemTag, Quantity, 0, LastFailure);
}

FNI_InventoryTransactionResult UNI_InventoryBaseComponent::ExecuteInventoryTransaction(
	const FNI_InventoryTransactionRequest& Request)
{
	return TryExecuteInventoryTransactionInternal(Request, true);
}

FNI_InventoryTransactionResult UNI_InventoryBaseComponent::TryExecuteInventoryTransaction(
	const FNI_InventoryTransactionRequest& Request)
{
	return TryExecuteInventoryTransactionInternal(Request, true);
}

FNI_InventoryTransactionResult UNI_InventoryBaseComponent::TryExecuteInventoryTransactionInternal(
	const FNI_InventoryTransactionRequest& Request, bool bBroadcastEvent)
{
	auto Finalize = [this, bBroadcastEvent](FNI_InventoryTransactionResult Result) -> FNI_InventoryTransactionResult
	{
		if (bBroadcastEvent)
		{
			OnInventoryTransactionCompleted.Broadcast(Result);
		}
		return Result;
	};

	if (!HasInventoryAuthority())
	{
		return Finalize(MakeTransactionResult(
			ENI_InventoryTransactionType::Move,
			ENI_InventoryTransactionFailureReason::NoAuthority,
			nullptr, Request.StackCount, 0, 0, 0));
	}

	UNI_InventoryBaseComponent* SourceInventory = Request.SourceInventory;
	UNI_InventoryBaseComponent* TargetInventory = Request.TargetInventory;
	if (!IsValid(SourceInventory) || !IsValid(TargetInventory))
	{
		return Finalize(MakeTransactionResult(
			ENI_InventoryTransactionType::Move,
			ENI_InventoryTransactionFailureReason::InvalidInventory,
			nullptr, Request.StackCount, 0, 0, 0));
	}

	const ENI_InventoryTransactionType TransactionType =
		ResolveTransactionType(SourceInventory, TargetInventory);

	if (SourceInventory->GetStorageMode() != ENI_InventoryStorageMode::Itemized ||
		TargetInventory->GetStorageMode() != ENI_InventoryStorageMode::Itemized)
	{
		return Finalize(MakeTransactionResult(
			TransactionType,
			ENI_InventoryTransactionFailureReason::UnsupportedStorageMode,
			nullptr, Request.StackCount, 0, 0, 0));
	}

	if (SourceInventory->IsShopInventory() && TargetInventory->IsShopInventory())
	{
		return Finalize(MakeTransactionResult(
			TransactionType,
			ENI_InventoryTransactionFailureReason::InvalidShop,
			nullptr, Request.StackCount, 0, 0, 0));
	}

	if (SourceInventory != this && !ValidateInventoryAccessOrEndInteraction(SourceInventory))
	{
		return Finalize(MakeTransactionResult(
			TransactionType,
			ENI_InventoryTransactionFailureReason::InteractionRequired,
			nullptr, Request.StackCount, 0, 0, 0));
	}

	if (TargetInventory != this && !ValidateInventoryAccessOrEndInteraction(TargetInventory))
	{
		return Finalize(MakeTransactionResult(
			TransactionType,
			ENI_InventoryTransactionFailureReason::InteractionRequired,
			nullptr, Request.StackCount, 0, 0, 0));
	}

	if (!SourceInventory->IsSlotIndexActive(Request.SourceSlotIndex))
	{
		return Finalize(MakeTransactionResult(
			TransactionType,
			ENI_InventoryTransactionFailureReason::InvalidSlot,
			nullptr, Request.StackCount, 0, 0, 0));
	}

	UNI_InventoryItem* SourceItem = SourceInventory->GetItemAtSlot(Request.SourceSlotIndex);
	if (!IsValid(SourceItem))
	{
		return Finalize(MakeTransactionResult(
			TransactionType,
			ENI_InventoryTransactionFailureReason::InvalidItem,
			nullptr, Request.StackCount, 0, 0, 0));
	}

	if (Request.StackCount <= 0)
	{
		return Finalize(MakeTransactionResult(
			TransactionType,
			ENI_InventoryTransactionFailureReason::InvalidQuantity,
			SourceItem, Request.StackCount, 0, 0, 0));
	}

	const int32 ClampedStackCount = FMath::Min(Request.StackCount, SourceItem->GetTotalStackCount());
	if (ClampedStackCount <= 0)
	{
		return Finalize(MakeTransactionResult(
			TransactionType,
			ENI_InventoryTransactionFailureReason::InvalidQuantity,
			SourceItem, Request.StackCount, 0, 0, 0));
	}

	FNI_InventoryTransactionResult Result;
	if (TransactionType == ENI_InventoryTransactionType::Buy)
	{
		Result = TryExecuteShopPurchase(Request, SourceItem, ClampedStackCount);
	}
	else if (TransactionType == ENI_InventoryTransactionType::Sell)
	{
		Result = TryExecuteShopSale(Request, SourceItem, ClampedStackCount);
	}
	else
	{
		if (!TargetInventory->IsSlotIndexActive(Request.TargetSlotIndex))
		{
			return Finalize(MakeTransactionResult(
				TransactionType,
				ENI_InventoryTransactionFailureReason::InvalidSlot,
				SourceItem, Request.StackCount, 0, 0, 0));
		}

		if (SourceInventory == TargetInventory && Request.SourceSlotIndex == Request.TargetSlotIndex)
		{
			return Finalize(MakeTransactionResult(
				TransactionType,
				ENI_InventoryTransactionFailureReason::SameSlot,
				SourceItem, Request.StackCount, 0, 0, 0));
		}

		if (SourceInventory != TargetInventory)
		{
			SourceInventory->FlushPortableContainersForItem(SourceItem);
		}

		const FNI_ItemManifest& SourceManifest = SourceItem->GetItemManifest();
		if (!TargetInventory->CanSlotAcceptManifest(Request.TargetSlotIndex, SourceManifest))
		{
			return Finalize(MakeTransactionResult(
				TransactionType,
				ENI_InventoryTransactionFailureReason::SlotFilterRejected,
				SourceItem, Request.StackCount, 0, 0, 0));
		}

		UNI_InventoryItem* TargetItem = TargetInventory->GetItemAtSlot(Request.TargetSlotIndex);
		if (!IsValid(TargetItem))
		{
			const bool bPlaced = TryPlaceItemIntoEmptySlot(
				SourceInventory, SourceItem, TargetInventory, Request.TargetSlotIndex, ClampedStackCount);
			Result = MakeTransactionResult(
				TransactionType,
				bPlaced ? ENI_InventoryTransactionFailureReason::None : ENI_InventoryTransactionFailureReason::NoRoom,
				SourceItem, Request.StackCount, bPlaced ? ClampedStackCount : 0, 0, 0);
		}
		else if (SourceItem->IsStackable() &&
			TargetItem->IsStackable() &&
			!RequiresSingleInstanceStack(SourceManifest) &&
			!RequiresSingleInstanceStack(TargetItem->GetItemManifest()) &&
			TargetItem->GetItemManifest().IsStackCompatibleWith(SourceManifest))
		{
			const int32 AvailableRoom = FMath::Max(0, TargetItem->GetMaxStackSize() - TargetItem->GetTotalStackCount());
			if (AvailableRoom > 0)
			{
				const int32 MergeCount = FMath::Min(ClampedStackCount, AvailableRoom);
				const bool bMerged = TryMergeItemStacks(
					SourceInventory, SourceItem, TargetInventory, TargetItem, MergeCount);
				Result = MakeTransactionResult(
					TransactionType,
					bMerged ? ENI_InventoryTransactionFailureReason::None : ENI_InventoryTransactionFailureReason::NoRoom,
					SourceItem, Request.StackCount, bMerged ? MergeCount : 0, 0, 0);
			}
			else if (ClampedStackCount == SourceItem->GetTotalStackCount())
			{
				if (!SourceInventory->CanSlotAcceptManifest(Request.SourceSlotIndex, TargetItem->GetItemManifest()))
				{
					Result = MakeTransactionResult(
						TransactionType,
						ENI_InventoryTransactionFailureReason::SlotFilterRejected,
						SourceItem, Request.StackCount, 0, 0, 0);
				}
				else
				{
					const bool bSwapped = TrySwapItems(SourceInventory, SourceItem, TargetInventory, TargetItem);
					Result = MakeTransactionResult(
						TransactionType,
						bSwapped ? ENI_InventoryTransactionFailureReason::None : ENI_InventoryTransactionFailureReason::NoRoom,
						SourceItem, Request.StackCount, bSwapped ? ClampedStackCount : 0, 0, 0);
				}
			}
			else
			{
				Result = MakeTransactionResult(
					TransactionType,
					ENI_InventoryTransactionFailureReason::PartialStackCannotSwap,
					SourceItem, Request.StackCount, 0, 0, 0);
			}
		}
		else if (ClampedStackCount == SourceItem->GetTotalStackCount())
		{
			if (!SourceInventory->CanSlotAcceptManifest(Request.SourceSlotIndex, TargetItem->GetItemManifest()))
			{
				Result = MakeTransactionResult(
					TransactionType,
					ENI_InventoryTransactionFailureReason::SlotFilterRejected,
					SourceItem, Request.StackCount, 0, 0, 0);
			}
			else
			{
				const bool bSwapped = TrySwapItems(SourceInventory, SourceItem, TargetInventory, TargetItem);
				Result = MakeTransactionResult(
					TransactionType,
					bSwapped ? ENI_InventoryTransactionFailureReason::None : ENI_InventoryTransactionFailureReason::NoRoom,
					SourceItem, Request.StackCount, bSwapped ? ClampedStackCount : 0, 0, 0);
			}
		}
		else
		{
			Result = MakeTransactionResult(
				TransactionType,
				ENI_InventoryTransactionFailureReason::PartialStackCannotSwap,
				SourceItem, Request.StackCount, 0, 0, 0);
		}
	}

	if (Result.bSuccess)
	{
		RefreshInteractionLocksForTransaction(Request);
		ForceInventoryReplicationUpdate(SourceInventory);
		if (TargetInventory != SourceInventory)
		{
			ForceInventoryReplicationUpdate(TargetInventory);
		}
	}

	return Finalize(Result);
}

FNI_InventoryTransactionResult UNI_InventoryBaseComponent::ExecuteInventoryCommand(
	const FNI_InventoryCommand& Command)
{
	FNI_InventoryTransactionResult Result;
	Result.CommandId = Command.CommandId;
	Result.RequestedStackCount = Command.Quantity;

	if (!HasInventoryAuthority())
	{
		Result.FailureReason = ENI_InventoryTransactionFailureReason::NoAuthority;
		Result.ServerRevision = ServerRevision;
		Result.bRollbackHint = true;
		return Result;
	}

	// Step 1: 幂等去重缓存检查
	if (Command.CommandId.IsValid() && FindIdempotentResult(Command.CommandId.ClientGuid, Result)) return Result;

	// Step 2: 解析源/目标库存组件（优先 PersistentInventoryId，再 TargetInventory 弱指针，最后 InteractionSide）
	UNI_InventoryBaseComponent* SourceComp = nullptr;
	if (!Command.SourceInventoryId.IsNone())
	{
		SourceComp = FindInventoryComponentById(Command.SourceInventoryId);
	}
	if (!IsValid(SourceComp))
	{
		SourceComp = ResolveInteractionSideInventory(Command.SourceSide);
	}

	UNI_InventoryBaseComponent* TargetComp = nullptr;
	if (!Command.TargetInventoryId.IsNone())
	{
		TargetComp = FindInventoryComponentById(Command.TargetInventoryId);
	}
	if (!IsValid(TargetComp) && Command.TargetInventory.IsValid())
	{
		TargetComp = Command.TargetInventory.Get();
	}
	if (!IsValid(TargetComp))
	{
		TargetComp = ResolveInteractionSideInventory(Command.TargetSide);
	}

	if (Command.CommandType == ENI_InventoryCommandType::Sort)
	{
		if (!IsValid(TargetComp)) TargetComp = SourceComp;
		if (!IsValid(TargetComp)) TargetComp = this;
		if (!IsValid(SourceComp)) SourceComp = TargetComp;
	}
	else if (Command.CommandType == ENI_InventoryCommandType::Unequip)
	{
		if (!IsValid(TargetComp)) TargetComp = this;
		if (!IsValid(SourceComp)) SourceComp = TargetComp;
	}
	else if (Command.CommandType == ENI_InventoryCommandType::Drop ||
		Command.CommandType == ENI_InventoryCommandType::Consume ||
		Command.CommandType == ENI_InventoryCommandType::Equip)
	{
		if (!IsValid(SourceComp)) SourceComp = this;
		if (!IsValid(TargetComp)) TargetComp = SourceComp;
	}

	UNI_InventoryBaseComponent* ExternalComp = nullptr;
	if (IsValid(SourceComp) && SourceComp != this) ExternalComp = SourceComp;
	else if (IsValid(TargetComp) && TargetComp != this) ExternalComp = TargetComp;

	auto CompleteAndRecord = [this, &Command, ExternalComp](FNI_InventoryTransactionResult InResult) -> FNI_InventoryTransactionResult
	{
		InResult.CommandId = Command.CommandId;
		InResult.ServerRevision = ServerRevision;
		InResult.ExternalServerRevision = IsValid(ExternalComp) ? ExternalComp->GetServerRevision() : 0;
		InResult.bRollbackHint = !InResult.bSuccess;

		if (Command.CommandId.IsValid())
		{
			RecordIdempotentResult(Command.CommandId.ClientGuid, InResult);
		}
		OnInventoryTransactionCompleted.Broadcast(InResult);
		return InResult;
	};

	if (!IsValid(SourceComp) || !IsValid(TargetComp))
	{
		Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidInventory;
		return CompleteAndRecord(Result);
	}

	// Step 3: 校验跨容器交互权限
	if (SourceComp != this && !ValidateInventoryAccessOrEndInteraction(SourceComp))
	{
		Result.FailureReason = ENI_InventoryTransactionFailureReason::InteractionRequired;
		return CompleteAndRecord(Result);
	}
	if (TargetComp != this && !ValidateInventoryAccessOrEndInteraction(TargetComp))
	{
		Result.FailureReason = ENI_InventoryTransactionFailureReason::InteractionRequired;
		return CompleteAndRecord(Result);
	}

	// Step 4: 校验客户端视图版本号（带智能放行：当目标实例在原槽位完整匹配时允许跳过过期版本拒绝）
	const int32 Tolerance = FMath::Max(1, UNI_DeveloperSettings::GetActiveConfig().NetworkAndPersistence.StaleRevisionToleranceThreshold);
	bool bIntactInstanceBypass = false;
	if (Command.TargetInstanceId.IsValid() && SourceComp->IsSlotIndexActive(Command.SourceSlotIndex))
	{
		if (const UNI_InventoryItem* IntactSource = SourceComp->GetItemAtSlot(Command.SourceSlotIndex);
			IsValid(IntactSource) && IntactSource->GetItemInstanceId() == Command.TargetInstanceId)
		{
			bIntactInstanceBypass = true;
		}
	}
	if (!bIntactInstanceBypass)
	{
		if (Command.ClientViewRevision > 0 && (ServerRevision - Command.ClientViewRevision) > Tolerance)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::StaleClientView;
			return CompleteAndRecord(Result);
		}
		if (IsValid(ExternalComp) && Command.ClientExternalViewRevision > 0 &&
			(ExternalComp->GetServerRevision() - Command.ClientExternalViewRevision) > Tolerance)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::StaleClientView;
			return CompleteAndRecord(Result);
		}
	}

	// Step 5: 校验 Itemized 存储模式（所有基于槽位的命令必须要求 Itemized，P2-04）
	const bool bRequiresSourceItemized = Command.CommandType != ENI_InventoryCommandType::Unequip;
	const bool bRequiresTargetItemized =
		Command.CommandType == ENI_InventoryCommandType::Move ||
		Command.CommandType == ENI_InventoryCommandType::Split ||
		Command.CommandType == ENI_InventoryCommandType::Merge ||
		Command.CommandType == ENI_InventoryCommandType::Swap ||
		Command.CommandType == ENI_InventoryCommandType::Buy ||
		Command.CommandType == ENI_InventoryCommandType::Sell ||
		Command.CommandType == ENI_InventoryCommandType::QuickTransfer ||
		Command.CommandType == ENI_InventoryCommandType::Unequip ||
		Command.CommandType == ENI_InventoryCommandType::Sort;

	if ((bRequiresSourceItemized && SourceComp->GetStorageMode() != ENI_InventoryStorageMode::Itemized) ||
		(bRequiresTargetItemized && TargetComp->GetStorageMode() != ENI_InventoryStorageMode::Itemized))
	{
		Result.FailureReason = ENI_InventoryTransactionFailureReason::UnsupportedStorageMode;
		return CompleteAndRecord(Result);
	}

	// Step 6: 商店命令白名单校验（放行 QuickTransfer 并路由至 ExecuteQuickTransfer，P1-01）
	const bool bSourceIsShop = SourceComp->IsShopInventory();
	const bool bTargetIsShop = TargetComp->IsShopInventory();
	if (bSourceIsShop || bTargetIsShop)
	{
		if (bSourceIsShop && bTargetIsShop)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidShop;
			return CompleteAndRecord(Result);
		}

		if (bSourceIsShop)
		{
			const bool bAllowedBuyCommand =
				Command.CommandType == ENI_InventoryCommandType::Move ||
				Command.CommandType == ENI_InventoryCommandType::Split ||
				Command.CommandType == ENI_InventoryCommandType::Buy ||
				Command.CommandType == ENI_InventoryCommandType::QuickTransfer;
			if (!bAllowedBuyCommand)
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
				return CompleteAndRecord(Result);
			}
		}

		if (bTargetIsShop)
		{
			const bool bAllowedSellCommand =
				Command.CommandType == ENI_InventoryCommandType::Move ||
				Command.CommandType == ENI_InventoryCommandType::Split ||
				Command.CommandType == ENI_InventoryCommandType::Sell ||
				Command.CommandType == ENI_InventoryCommandType::QuickTransfer;
			if (!bAllowedSellCommand)
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
				return CompleteAndRecord(Result);
			}
		}

		if (Command.CommandType == ENI_InventoryCommandType::QuickTransfer)
		{
			if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableQuickTransfer)
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
				return CompleteAndRecord(Result);
			}

			UNI_InventoryItem* SourceItem = SourceComp->GetItemAtSlot(Command.SourceSlotIndex);
			if (!IsValid(SourceItem))
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidItem;
				return CompleteAndRecord(Result);
			}
			if (Command.TargetInstanceId.IsValid() && SourceItem->GetItemInstanceId() != Command.TargetInstanceId)
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::StaleClientView;
				return CompleteAndRecord(Result);
			}

			int32 TransferredCount = 0;
			ENI_InventoryTransactionFailureReason QuickFailReason = ENI_InventoryTransactionFailureReason::None;
			const FGameplayTag CachedTag = SourceItem->GetItemTypeTag();
			const int32 CachedUnitPrice = bSourceIsShop
				? SourceComp->GetEffectiveShopUnitPrice(SourceItem, true, TargetComp->GetOwner())
				: TargetComp->GetEffectiveShopUnitPrice(SourceItem, false, SourceComp->GetOwner());
			const bool bQuickOk = ExecuteQuickTransfer(
				SourceComp, Command.SourceSlotIndex, TargetComp, &TransferredCount, &QuickFailReason);

			Result.bSuccess = bQuickOk;
			Result.TransactionType = bSourceIsShop ? ENI_InventoryTransactionType::Buy : ENI_InventoryTransactionType::Sell;
			Result.FailureReason = bQuickOk ? ENI_InventoryTransactionFailureReason::None : QuickFailReason;
			Result.ItemTag = CachedTag;
			Result.ChangedStackCount = TransferredCount;
			Result.UnitPrice = CachedUnitPrice;
			Result.TotalPrice = CalculateTransactionTotal(CachedUnitPrice, TransferredCount);
			return CompleteAndRecord(Result);
		}

		// Buy / Sell / Move / Split 走内部无重复广播的交易路径 (P2-03)
		if (Command.TargetInstanceId.IsValid())
		{
			UNI_InventoryItem* SourceItem = SourceComp->GetItemAtSlot(Command.SourceSlotIndex);
			if (!IsValid(SourceItem) || SourceItem->GetItemInstanceId() != Command.TargetInstanceId)
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::StaleClientView;
				return CompleteAndRecord(Result);
			}
		}

		FNI_InventoryTransactionRequest TxRequest;
		TxRequest.SourceInventory = SourceComp;
		TxRequest.SourceSlotIndex = Command.SourceSlotIndex;
		TxRequest.TargetInventory = TargetComp;
		TxRequest.TargetSlotIndex = Command.TargetSlotIndex;
		TxRequest.StackCount = Command.Quantity;
		Result = TryExecuteInventoryTransactionInternal(TxRequest, false);
		return CompleteAndRecord(Result);
	}

	// 非商店场景拒绝 Buy / Sell
	if (Command.CommandType == ENI_InventoryCommandType::Buy ||
		Command.CommandType == ENI_InventoryCommandType::Sell)
	{
		Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidShop;
		return CompleteAndRecord(Result);
	}

	// Step 7: 执行具体命令
	FScopedRevisionBatcher SourceBatcher(SourceComp);
	FScopedRevisionBatcher TargetBatcher(TargetComp != SourceComp ? TargetComp : nullptr);

	auto ValidateSourceItemAndInstance = [&Command, SourceComp, TargetComp, &Result](bool bRequireExactInstanceId = false) -> UNI_InventoryItem*
	{
		if (!SourceComp->IsSlotIndexActive(Command.SourceSlotIndex))
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidSlot;
			return nullptr;
		}
		UNI_InventoryItem* SourceItem = SourceComp->GetItemAtSlot(Command.SourceSlotIndex);
		if (!IsValid(SourceItem))
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidItem;
			return nullptr;
		}
		if (Command.TargetInstanceId.IsValid() && SourceItem->GetItemInstanceId() != Command.TargetInstanceId)
		{
			// 拆堆后链式拖拽容错：同质可堆叠物品允许匹配母堆 ID，但异种物品或 Equip 命令（P1-41）必须严格拦截
			bool bFungibleChainAllowed = false;
			if (!bRequireExactInstanceId &&
				SourceItem->IsStackable() &&
				!RequiresSingleInstanceStack(SourceItem->GetItemManifest()))
			{
				const UNI_InventoryItem* RefItem = SourceComp->FindItemByInstanceId(Command.TargetInstanceId);
				if (!IsValid(RefItem) && IsValid(TargetComp) && TargetComp != SourceComp)
				{
					RefItem = TargetComp->FindItemByInstanceId(Command.TargetInstanceId);
				}
				if (IsValid(RefItem) &&
					RefItem->IsStackable() &&
					!RequiresSingleInstanceStack(RefItem->GetItemManifest()) &&
					SourceItem->GetItemManifest().IsStackCompatibleWith(RefItem->GetItemManifest()))
				{
					bFungibleChainAllowed = true;
				}
			}

			if (!bFungibleChainAllowed)
			{
				Result.FailureReason = bRequireExactInstanceId
					? ENI_InventoryTransactionFailureReason::StaleClientView
					: ENI_InventoryTransactionFailureReason::InvalidItem;
				return nullptr;
			}
		}
		Result.ItemTag = SourceItem->GetItemTypeTag();
		return SourceItem;
	};

	switch (Command.CommandType)
	{
	case ENI_InventoryCommandType::Move:
	case ENI_InventoryCommandType::Split:
	case ENI_InventoryCommandType::Merge:
	case ENI_InventoryCommandType::Swap:
	{
		if (SourceComp == TargetComp && Command.SourceSlotIndex == Command.TargetSlotIndex)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::SameSlot;
			break;
		}

		UNI_InventoryItem* SourceItem = ValidateSourceItemAndInstance(false);
		if (!IsValid(SourceItem)) break;

		const int32 PreSourceCount = SourceItem->GetTotalStackCount();
		if (Command.CommandType == ENI_InventoryCommandType::Split)
		{
			if (Command.Quantity <= 0 || Command.Quantity >= PreSourceCount ||
				!SourceItem->IsStackable() || RequiresSingleInstanceStack(SourceItem->GetItemManifest()))
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidQuantity;
				break;
			}
			if (!TargetComp->IsSlotIndexActive(Command.TargetSlotIndex) ||
				IsValid(TargetComp->GetItemAtSlot(Command.TargetSlotIndex)))
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::NoRoom;
				break;
			}
		}
		else if (Command.CommandType == ENI_InventoryCommandType::Swap)
		{
			if (Command.Quantity != PreSourceCount)
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::PartialStackCannotSwap;
				break;
			}
		}

		FNI_InventoryTransactionRequest TxRequest;
		TxRequest.SourceInventory = SourceComp;
		TxRequest.SourceSlotIndex = Command.SourceSlotIndex;
		TxRequest.TargetInventory = TargetComp;
		TxRequest.TargetSlotIndex = Command.TargetSlotIndex;
		TxRequest.StackCount = Command.Quantity;
		Result = TryExecuteInventoryTransactionInternal(TxRequest, false);

		// 防御交换后 SourceSlot 持有不同物品导致的负 ChangedStackCount (P2-11)
		if (Result.bSuccess)
		{
			UNI_InventoryItem* PostSourceItem = SourceComp->GetItemAtSlot(Command.SourceSlotIndex);
			if (PostSourceItem == SourceItem)
			{
				Result.ChangedStackCount = FMath::Max(0, PreSourceCount - PostSourceItem->GetTotalStackCount());
			}
			else
			{
				Result.ChangedStackCount = FMath::Max(0, Result.ChangedStackCount);
			}
		}
		break;
	}

	case ENI_InventoryCommandType::Drop:
	{
		if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnableWorldItemDrop)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
			break;
		}
		UNI_InventoryItem* SourceItem = ValidateSourceItemAndInstance();
		if (!IsValid(SourceItem)) break;

		const int32 DropCount = FMath::Clamp(Command.Quantity, 1, SourceItem->GetTotalStackCount());
		if (DropCount <= 0)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidQuantity;
			break;
		}

		// 先刷盘便携袋，Spawn 成功后再关闭并扣减库存 (P3-06)
		SourceComp->FlushPortableContainersForItem(SourceItem);
		const AActor* SpawnOrigin = ResolveViewerDropSpawnOrigin(this, SourceComp);
		if (!SourceComp->SpawnDroppedItemFromOrigin(SourceItem, DropCount, SpawnOrigin))
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidItem;
			break;
		}

		if (DropCount >= SourceItem->GetTotalStackCount())
		{
			SourceComp->FlushAndClosePortableContainersForItem(SourceItem);
			SourceComp->RemoveInventoryItem(SourceItem);
		}
		else
		{
			SourceComp->SetInventoryItemStackCount(SourceItem, SourceItem->GetTotalStackCount() - DropCount, true);
		}

		Result.bSuccess = true;
		Result.ChangedStackCount = DropCount;
		break;
	}

	case ENI_InventoryCommandType::Consume:
	{
		if (!UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableItemConsumption)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
			break;
		}
		UNI_InventoryItem* SourceItem = ValidateSourceItemAndInstance();
		if (!IsValid(SourceItem)) break;

		APlayerController* ConsumerPC = ResolvePlayerControllerOwner();
		const bool bConsumed = ConsumeInventoryItemInternal(SourceComp, SourceItem, ConsumerPC);
		Result.bSuccess = bConsumed;
		Result.ChangedStackCount = bConsumed ? 1 : 0;
		Result.FailureReason = bConsumed
			? ENI_InventoryTransactionFailureReason::None
			: ENI_InventoryTransactionFailureReason::InvalidItem;
		break;
	}

	case ENI_InventoryCommandType::QuickTransfer:
	{
		if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableQuickTransfer)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
			break;
		}
		UNI_InventoryItem* SourceItem = ValidateSourceItemAndInstance();
		if (!IsValid(SourceItem)) break;

		int32 TransferredCount = 0;
		ENI_InventoryTransactionFailureReason QuickFailReason = ENI_InventoryTransactionFailureReason::None;
		const bool bQuickOk = ExecuteQuickTransfer(
			SourceComp, Command.SourceSlotIndex, TargetComp, &TransferredCount, &QuickFailReason);
		Result.bSuccess = bQuickOk;
		Result.ChangedStackCount = TransferredCount;
		Result.FailureReason = bQuickOk ? ENI_InventoryTransactionFailureReason::None : QuickFailReason;
		break;
	}

	case ENI_InventoryCommandType::Sort:
	{
		if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableInventorySorting)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
			break;
		}
		const bool bSorted = TargetComp->ExecuteSortInventory(Command.SortRule, Command.bIncludeHotbarInSort);
		Result.bSuccess = bSorted;
		Result.FailureReason = bSorted
			? ENI_InventoryTransactionFailureReason::None
			: ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
		break;
	}

	case ENI_InventoryCommandType::Equip:
	{
		if (!UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableEquipmentOperations)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
			break;
		}
		// P1-41: 严格校验 SourceItem 与 Command.TargetInstanceId 精确匹配（禁止 Equip 走同质容错）
		UNI_InventoryItem* SourceItem = ValidateSourceItemAndInstance(true);
		if (!IsValid(SourceItem)) break;

		AActor* EquipmentTargetActor = nullptr;
		INI_EquipmentProviderInterface* EquipmentProvider = ResolveEquipmentProviderForActor(nullptr, EquipmentTargetActor);
		if (!EquipmentProvider || !IsValid(EquipmentTargetActor))
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
			break;
		}

		// 刷盘便携袋并缓存 ManifestToEquip，严禁删除后再读 SourceItem (P2-04, P3-06)
		SourceComp->FlushPortableContainersForItem(SourceItem);
		FNI_ItemManifest ManifestToEquip = SourceItem->GetItemManifestSnapshotWithStackCount();
		const int32 OriginalStackCount = SourceItem->GetTotalStackCount();
		if (OriginalStackCount > 1)
		{
			ManifestToEquip.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
		}
		ManifestToEquip.SetTotalStackCount(1);

		FGameplayTag ResolvedSlotTag = Command.EquipmentSlotTag;
		FGameplayTag EquipFailTag;
		if (ResolvedSlotTag.IsValid())
		{
			if (!EquipmentProvider->CanEquipItem(EquipmentTargetActor, ResolvedSlotTag, ManifestToEquip, EquipFailTag))
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::SlotFilterRejected;
				Result.FailureReasonTag = EquipFailTag;
				break;
			}
		}
		else
		{
			TArray<FGameplayTag> SupportedSlots;
			EquipmentProvider->GetSupportedEquipmentSlots(EquipmentTargetActor, SupportedSlots);
			for (const FGameplayTag& CandidateSlot : SupportedSlots)
			{
				FGameplayTag CandidateFailTag;
				if (EquipmentProvider->CanEquipItem(EquipmentTargetActor, CandidateSlot, ManifestToEquip, CandidateFailTag))
				{
					ResolvedSlotTag = CandidateSlot;
					break;
				}
			}
			if (!ResolvedSlotTag.IsValid())
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::SlotFilterRejected;
				break;
			}
		}

		// P2-04: 提前预检被替换下的旧装备能否合法安置回库存，避免先穿后滚产生副作用
		FNI_ItemManifest ExistingEquippedManifest;
		const bool bHasExistingEquipped =
			EquipmentProvider->GetEquippedItemManifest(EquipmentTargetActor, ResolvedSlotTag, ExistingEquippedManifest) &&
			ExistingEquippedManifest.GetItemTypeTag().IsValid();

		UNI_InventoryBaseComponent* ReturnDestComp = (SourceComp == this || AreCoOwnedInventories(SourceComp, this)) ? SourceComp : this;
		int32 DisplacedDestSlot = INDEX_NONE;
		if (bHasExistingEquipped)
		{
			if (ReturnDestComp == SourceComp && OriginalStackCount == 1 &&
				ReturnDestComp->CanSlotAcceptManifest(Command.SourceSlotIndex, ExistingEquippedManifest))
			{
				DisplacedDestSlot = Command.SourceSlotIndex;
			}
			else
			{
				DisplacedDestSlot = ReturnDestComp->FindFirstEmptySlotForManifest(ExistingEquippedManifest);
			}
			if (DisplacedDestSlot == INDEX_NONE)
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::NoRoom;
				break;
			}
		}

		const FNI_EquipmentOperationResult EquipOpResult =
			EquipmentProvider->EquipItem(EquipmentTargetActor, ResolvedSlotTag, ManifestToEquip);
		if (!EquipOpResult.bSuccess)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::SlotFilterRejected;
			Result.FailureReasonTag = EquipOpResult.FailureReasonTag;
			break;
		}

		if (OriginalStackCount <= 1)
		{
			SourceComp->FlushAndClosePortableContainersForItem(SourceItem);
			SourceComp->RemoveInventoryItem(SourceItem);
		}
		else
		{
			SourceComp->SetInventoryItemStackCount(SourceItem, OriginalStackCount - 1, true);
		}

		if (EquipOpResult.DisplacedManifest.GetItemTypeTag().IsValid())
		{
			int32 FinalDisplacedSlot = DisplacedDestSlot;
			if (!ReturnDestComp->IsSlotIndexActive(FinalDisplacedSlot) ||
				IsValid(ReturnDestComp->GetItemAtSlot(FinalDisplacedSlot)) ||
				!ReturnDestComp->CanSlotAcceptManifest(FinalDisplacedSlot, EquipOpResult.DisplacedManifest))
			{
				FinalDisplacedSlot = ReturnDestComp->FindFirstEmptySlotForManifest(EquipOpResult.DisplacedManifest);
			}

			if (FinalDisplacedSlot != INDEX_NONE)
			{
				const int32 DisplacedStack = FMath::Max(1, EquipOpResult.DisplacedManifest.GetTotalStackCount());
				ReturnDestComp->CreateItemCopyAtSlot(EquipOpResult.DisplacedManifest, DisplacedStack, FinalDisplacedSlot);
			}
			else
			{
				// 兜底：若槽位因极端副作用失效，将旧装备安全转入失物招领箱避免丢失
				FNI_LostAndFoundEntry Entry;
				Entry.OriginalTag = EquipOpResult.DisplacedManifest.GetItemTypeTag();
				Entry.SavedSlotIndex = INDEX_NONE;
				Entry.StackCount = FMath::Max(1, EquipOpResult.DisplacedManifest.GetTotalStackCount());
				Entry.RawManifestSnapshot = EquipOpResult.DisplacedManifest;
				Entry.FailureReasonTag = NI::LostAndFound::Reason::SlotOverflow.GetTag();
				Entry.LostTimestamp = FDateTime::UtcNow();
				ReturnDestComp->AddLostAndFoundEntry(Entry);
			}
		}

		Result.bSuccess = true;
		Result.ChangedStackCount = 1;
		break;
	}

	case ENI_InventoryCommandType::Unequip:
	{
		if (!UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableEquipmentOperations)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
			break;
		}

		AActor* EquipmentTargetActor = nullptr;
		INI_EquipmentProviderInterface* EquipmentProvider = ResolveEquipmentProviderForActor(nullptr, EquipmentTargetActor);
		if (!EquipmentProvider || !IsValid(EquipmentTargetActor))
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
			break;
		}

		FGameplayTag SlotToUnequip = Command.EquipmentSlotTag;
		FNI_ItemManifest EquippedManifest;
		if (SlotToUnequip.IsValid())
		{
			// P1-23: 明确传入 EquipmentSlotTag 时严禁跨槽兜底卸载其他装备
			if (!EquipmentProvider->GetEquippedItemManifest(EquipmentTargetActor, SlotToUnequip, EquippedManifest) ||
				!EquippedManifest.GetItemTypeTag().IsValid())
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidItem;
				break;
			}
		}
		else
		{
			TArray<FGameplayTag> EquippedSlots;
			EquipmentProvider->GetAllEquippedSlots(EquipmentTargetActor, EquippedSlots);
			for (const FGameplayTag& CandidateSlot : EquippedSlots)
			{
				FNI_ItemManifest CandidateManifest;
				if (EquipmentProvider->GetEquippedItemManifest(EquipmentTargetActor, CandidateSlot, CandidateManifest) &&
					CandidateManifest.GetItemTypeTag().IsValid())
				{
					if (!Command.TargetInstanceId.IsValid() || CandidateManifest.GetInstanceId() == Command.TargetInstanceId)
					{
						SlotToUnequip = CandidateSlot;
						EquippedManifest = CandidateManifest;
						break;
					}
				}
			}
			if (!SlotToUnequip.IsValid())
			{
				Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidItem;
				break;
			}
		}

		if (Command.TargetInstanceId.IsValid() && EquippedManifest.GetInstanceId() != Command.TargetInstanceId)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::StaleClientView;
			break;
		}

		int32 DestSlot = INDEX_NONE;
		if (TargetComp->IsSlotIndexActive(Command.TargetSlotIndex) &&
			!IsValid(TargetComp->GetItemAtSlot(Command.TargetSlotIndex)) &&
			TargetComp->CanSlotAcceptManifest(Command.TargetSlotIndex, EquippedManifest))
		{
			DestSlot = Command.TargetSlotIndex;
		}
		else
		{
			DestSlot = TargetComp->FindFirstEmptySlotForManifest(EquippedManifest);
		}

		if (DestSlot == INDEX_NONE)
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::NoRoom;
			break;
		}

		const FNI_EquipmentOperationResult UnequipOpResult =
			EquipmentProvider->UnequipItem(EquipmentTargetActor, SlotToUnequip);
		if (!UnequipOpResult.bSuccess || !UnequipOpResult.DisplacedManifest.GetItemTypeTag().IsValid())
		{
			Result.FailureReason = ENI_InventoryTransactionFailureReason::InvalidItem;
			Result.FailureReasonTag = UnequipOpResult.FailureReasonTag;
			break;
		}

		const int32 UnequipStack = FMath::Max(1, UnequipOpResult.DisplacedManifest.GetTotalStackCount());
		TargetComp->CreateItemCopyAtSlot(UnequipOpResult.DisplacedManifest, UnequipStack, DestSlot);
		Result.bSuccess = true;
		Result.ItemTag = UnequipOpResult.DisplacedManifest.GetItemTypeTag();
		Result.ChangedStackCount = UnequipStack;
		break;
	}

	default:
		Result.FailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
		break;
	}

	if (Result.bSuccess)
	{
		SourceComp->BroadcastInventoryViewChanged();
		if (TargetComp != SourceComp)
		{
			TargetComp->BroadcastInventoryViewChanged();
		}
		SourceBatcher.Commit();
		TargetBatcher.Commit();
		ForceInventoryReplicationUpdate(SourceComp);
		if (TargetComp != SourceComp)
		{
			ForceInventoryReplicationUpdate(TargetComp);
		}
	}
	else
	{
		SourceBatcher.DiscardRevisionIncrement();
		TargetBatcher.DiscardRevisionIncrement();
	}

	return CompleteAndRecord(Result);
}

bool UNI_InventoryBaseComponent::Server_ExecuteInventoryCommand_Validate(
	const FNI_InventoryCommand& Command)
{
	if (Command.CommandType == ENI_InventoryCommandType::None) return false;
	if (Command.Quantity <= 0 || Command.Quantity > 1000000) return false;
	if (Command.SourceSlotIndex < INDEX_NONE || Command.SourceSlotIndex > 10000) return false;
	if (Command.TargetSlotIndex < INDEX_NONE || Command.TargetSlotIndex > 10000) return false;
	return true;
}

void UNI_InventoryBaseComponent::Server_ExecuteInventoryCommand_Implementation(
	const FNI_InventoryCommand& Command)
{
	if (!ValidatePlayerOwnedServerRpcCaller()) return;

	const bool bHeavyCommand =
		Command.CommandType == ENI_InventoryCommandType::Sort ||
		Command.CommandType == ENI_InventoryCommandType::Drop;
	if (!CheckServerRpcRateLimit(bHeavyCommand)) return;

	const FNI_InventoryTransactionResult Result = ExecuteInventoryCommand(Command);
	Client_OnInventoryCommandResult(Result);
}

void UNI_InventoryBaseComponent::Client_OnInventoryCommandResult_Implementation(
	const FNI_InventoryTransactionResult& Result)
{
	int32 FoundIdx = INDEX_NONE;
	for (int32 i = 0; i < PendingPredictions.Num(); ++i)
	{
		if (PendingPredictions[i].CommandId == Result.CommandId)
		{
			FoundIdx = i;
			break;
		}
	}

	if (FoundIdx != INDEX_NONE)
	{
		if (Result.bSuccess)
		{
			PendingPredictions[FoundIdx].bAckedByServer = true;
			PendingPredictions[FoundIdx].ExpectedServerRevision = Result.ServerRevision;
			PendingPredictions[FoundIdx].ExpectedExternalServerRevision = Result.ExternalServerRevision;
			ReconcilePendingPredictions();
		}
		else
		{
			// 服务端拒绝该命令：立即移除并清理对应外部预测，回滚 UI 视图
			const FNI_PendingCommandPrediction RejectedPred = PendingPredictions[FoundIdx];
			PendingPredictions.RemoveAt(FoundIdx);
			if (RejectedPred.ExternalTargetInventory.IsValid())
			{
				RejectedPred.ExternalTargetInventory->RemoveIncomingExternalPrediction(RejectedPred.CommandId);
				RejectedPred.ExternalTargetInventory->BroadcastInventoryViewChanged();
			}
			if (PendingPredictions.IsEmpty())
			{
				if (UWorld* World = GetWorld())
				{
					World->GetTimerManager().ClearTimer(PredictionTimeoutTimerHandle);
				}
			}
			BroadcastInventoryViewChanged();
			BroadcastSelectedHotbarItemChanged();
		}
	}
	else if (!Result.bSuccess)
	{
		BroadcastInventoryViewChanged();
	}

	OnInventoryTransactionCompleted.Broadcast(Result);
}

bool UNI_InventoryBaseComponent::CanPreflightShopCommand(
	const FNI_InventoryCommand& Command) const
{
	if (!UNI_DeveloperSettings::GetActiveConfig().ShopAndEconomy.bEnableShopTransactions) return false;
	if (Command.Quantity <= 0) return false;

	const UNI_InventoryBaseComponent* SourceComp = nullptr;
	if (!Command.SourceInventoryId.IsNone()) SourceComp = FindInventoryComponentById(Command.SourceInventoryId);
	if (!IsValid(SourceComp)) SourceComp = ResolveInteractionSideInventory(Command.SourceSide);

	const UNI_InventoryBaseComponent* TargetComp = nullptr;
	if (!Command.TargetInventoryId.IsNone()) TargetComp = FindInventoryComponentById(Command.TargetInventoryId);
	if (!IsValid(TargetComp) && Command.TargetInventory.IsValid()) TargetComp = Command.TargetInventory.Get();
	if (!IsValid(TargetComp)) TargetComp = ResolveInteractionSideInventory(Command.TargetSide);

	if (!IsValid(SourceComp) || !IsValid(TargetComp)) return false;
	if (SourceComp->IsShopInventory() && TargetComp->IsShopInventory()) return false;
	if (!SourceComp->IsSlotIndexActive(Command.SourceSlotIndex)) return false;

	const UNI_InventoryItem* SourceItem = SourceComp->GetItemAtSlot(Command.SourceSlotIndex);
	if (!IsValid(SourceItem)) return false;
	if (Command.TargetInstanceId.IsValid() && SourceItem->GetItemInstanceId() != Command.TargetInstanceId) return false;

	const int32 DesiredQty = FMath::Min(Command.Quantity, SourceItem->GetTotalStackCount());
	if (DesiredQty <= 0) return false;

	if (SourceComp->IsShopInventory())
	{
		if (!SourceComp->CanShopSellToPlayers()) return false;
		ENI_InventoryTransactionFailureReason FailReason = ENI_InventoryTransactionFailureReason::None;
		int32 UnitPrice = 0;
		if (!TargetComp->CanBuyerPurchaseFromShopSlot(SourceComp, Command.SourceSlotIndex, DesiredQty, FailReason, UnitPrice)) return false;
		if (Command.TargetSlotIndex != INDEX_NONE)
		{
			if (!TargetComp->CanSlotAcceptManifest(Command.TargetSlotIndex, SourceItem->GetItemManifest())) return false;
		}
		else
		{
			const FNI_ItemManifest& SourceManifest = SourceItem->GetItemManifest();
			bool bHasRoom = TargetComp->FindFirstEmptySlotForManifest(SourceManifest) != INDEX_NONE;
			if (!bHasRoom && SourceItem->IsStackable() && !RequiresSingleInstanceStack(SourceManifest))
			{
				const int32 TargetSlots = TargetComp->GetInventorySlotCount();
				for (int32 SlotIdx = 0; SlotIdx < TargetSlots; ++SlotIdx)
				{
					const UNI_InventoryItem* Existing = TargetComp->GetItemAtSlot(SlotIdx);
					if (IsValid(Existing) && Existing->IsStackable() &&
						Existing->GetTotalStackCount() < Existing->GetMaxStackSize() &&
						Existing->GetItemManifest().IsStackCompatibleWith(SourceManifest))
					{
						bHasRoom = true;
						break;
					}
				}
			}
			if (!bHasRoom) return false;
		}
		return true;
	}

	if (TargetComp->IsShopInventory())
	{
		if (!TargetComp->IsItemSellableToShop(SourceItem)) return false;
		const int32 UnitPrice = TargetComp->GetEffectiveShopUnitPrice(SourceItem, false, SourceComp->GetOwner());
		if (UnitPrice <= 0 && !TargetComp->IsAllowZeroPriceSale()) return false;
		if (TargetComp->DoesShopRequireMoneyToBuyFromPlayers())
		{
			const int32 TotalPrice = CalculateTransactionTotal(UnitPrice, DesiredQty);
			if (TargetComp->GetMoney() < TotalPrice) return false;
		}
		return true;
	}

	return false;
}

bool UNI_InventoryBaseComponent::SubmitInventoryCommand(FNI_InventoryCommand Command)
{
	if (Command.CommandType == ENI_InventoryCommandType::None) return false;
	if (!Command.CommandId.IsValid())
	{
		Command.CommandId = FNI_InventoryCommandId::GenerateNew(static_cast<int64>(NextClientCommandSequence++));
	}

	if (HasInventoryAuthority()) return ExecuteInventoryCommand(Command).bSuccess;

	Command.ClientViewRevision = ServerRevision;
	UNI_InventoryBaseComponent* ExternalTarget = nullptr;
	if (!Command.TargetInventoryId.IsNone()) ExternalTarget = FindInventoryComponentById(Command.TargetInventoryId);
	if ((!IsValid(ExternalTarget) || ExternalTarget == this) && !Command.SourceInventoryId.IsNone())
	{
		ExternalTarget = FindInventoryComponentById(Command.SourceInventoryId);
	}
	if ((!IsValid(ExternalTarget) || ExternalTarget == this) && Command.TargetInventory.IsValid())
	{
		ExternalTarget = Command.TargetInventory.Get();
	}
	if ((!IsValid(ExternalTarget) || ExternalTarget == this) &&
		(Command.TargetSide == ENI_InventoryInteractionSide::Target || Command.SourceSide == ENI_InventoryInteractionSide::Target))
	{
		ExternalTarget = ResolveInteractionSideInventory(ENI_InventoryInteractionSide::Target);
	}
	if (IsValid(ExternalTarget) && ExternalTarget != this)
	{
		Command.ClientExternalViewRevision = ExternalTarget->GetServerRevision();
	}

	// P1-01: Buy / Sell 跳过本地槽位乐观覆盖，经商店预检后直发 Server RPC（避免被预测层阻断）
	const bool bIsShopBuyOrSell =
		Command.CommandType == ENI_InventoryCommandType::Buy ||
		Command.CommandType == ENI_InventoryCommandType::Sell ||
		((Command.CommandType == ENI_InventoryCommandType::Move ||
		  Command.CommandType == ENI_InventoryCommandType::Split) &&
		 ((IsValid(ExternalTarget) && ExternalTarget->IsShopInventory()) || IsShopInventory()));

	if (bIsShopBuyOrSell)
	{
		if (!CanPreflightShopCommand(Command)) return false;
		Server_ExecuteInventoryCommand(Command);
		return true;
	}

	const FNI_NetworkAndPersistenceFeatureConfig& NetConfig =
		UNI_DeveloperSettings::GetActiveConfig().NetworkAndPersistence;

	if (NetConfig.bEnableClientOptimisticPrediction)
	{
		FNI_PendingCommandPrediction Prediction;
		if (!TryBuildClientPrediction(Command, Prediction)) return false;

		if (!Prediction.LocalSlotOverrides.IsEmpty() || !Prediction.ExternalSlotOverrides.IsEmpty())
		{
			Prediction.CommandId = Command.CommandId;
			Prediction.CommandType = Command.CommandType;
			Prediction.ClientTimestamp = FPlatformTime::Seconds();
			Prediction.ExpectedServerRevision = Command.ClientViewRevision;
			Prediction.ExpectedExternalServerRevision = Command.ClientExternalViewRevision;
			PendingPredictions.Add(Prediction);

			if (Prediction.ExternalTargetInventory.IsValid() && !Prediction.ExternalSlotOverrides.IsEmpty())
			{
				// P1-05: 传入发起者指针以便 OnRep_ServerRevision 精确唤醒
				Prediction.ExternalTargetInventory->AddIncomingExternalPrediction(
					Prediction.CommandId, Prediction.ExternalSlotOverrides, this);
				Prediction.ExternalTargetInventory->BroadcastInventoryViewChanged();
			}

			if (UWorld* World = GetWorld(); IsValid(World) && !World->GetTimerManager().IsTimerActive(PredictionTimeoutTimerHandle))
			{
				World->GetTimerManager().SetTimer(
					PredictionTimeoutTimerHandle,
					this,
					&UNI_InventoryBaseComponent::ReconcilePendingPredictions,
					0.5f,
					true);
			}

			BroadcastInventoryViewChanged();
			BroadcastSelectedHotbarItemChanged();
		}
	}

	Server_ExecuteInventoryCommand(Command);
	return true;
}

bool UNI_InventoryBaseComponent::TryBuildClientPrediction(
	const FNI_InventoryCommand& Command,
	FNI_PendingCommandPrediction& OutPrediction) const
{
	OutPrediction = FNI_PendingCommandPrediction();
	OutPrediction.CommandId = Command.CommandId;
	OutPrediction.CommandType = Command.CommandType;

	// 保持现有自动化测试契约：Buy / Sell 不构造假预测覆盖（由 SubmitInventoryCommand 直发 RPC）
	if (Command.CommandType == ENI_InventoryCommandType::Buy || Command.CommandType == ENI_InventoryCommandType::Sell || Command.CommandType == ENI_InventoryCommandType::None) return false;

	UNI_InventoryBaseComponent* SourceComp = nullptr;
	if (!Command.SourceInventoryId.IsNone()) SourceComp = FindInventoryComponentById(Command.SourceInventoryId);
	if (!IsValid(SourceComp)) SourceComp = ResolveInteractionSideInventory(Command.SourceSide);

	UNI_InventoryBaseComponent* TargetComp = nullptr;
	if (!Command.TargetInventoryId.IsNone()) TargetComp = FindInventoryComponentById(Command.TargetInventoryId);
	if (!IsValid(TargetComp) && Command.TargetInventory.IsValid()) TargetComp = Command.TargetInventory.Get();
	if (!IsValid(TargetComp)) TargetComp = ResolveInteractionSideInventory(Command.TargetSide);

	if (Command.CommandType == ENI_InventoryCommandType::Sort)
	{
		if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableInventorySorting) return false;
		UNI_InventoryBaseComponent* SortTarget = IsValid(TargetComp) ? TargetComp : const_cast<UNI_InventoryBaseComponent*>(this);
		return IsValid(SortTarget) && !SortTarget->IsShopInventory() && SortTarget->GetStorageMode() == ENI_InventoryStorageMode::Itemized;
	}

	if (Command.CommandType == ENI_InventoryCommandType::Unequip)
	{
		if (!UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableEquipmentOperations) return false;
		UNI_InventoryBaseComponent* DestComp = IsValid(TargetComp) ? TargetComp : const_cast<UNI_InventoryBaseComponent*>(this);
		if (!IsValid(DestComp) || DestComp->GetStorageMode() != ENI_InventoryStorageMode::Itemized) return false;

		AActor* EquipActor = nullptr;
		INI_EquipmentProviderInterface* Provider = ResolveEquipmentProviderForActor(nullptr, EquipActor);
		if (!Provider || !IsValid(EquipActor)) return false;

		FNI_ItemManifest EquippedManifest;
		if (Command.EquipmentSlotTag.IsValid())
		{
			// P1-23: 指定槽位为空时直接拒绝，禁止兜底其他槽位
			if (!Provider->GetEquippedItemManifest(EquipActor, Command.EquipmentSlotTag, EquippedManifest) || !EquippedManifest.GetItemTypeTag().IsValid()) return false;
		}
		else
		{
			TArray<FGameplayTag> EquippedSlots;
			Provider->GetAllEquippedSlots(EquipActor, EquippedSlots);
			bool bFoundAny = false;
			for (const FGameplayTag& SlotTag : EquippedSlots)
			{
				if (Provider->GetEquippedItemManifest(EquipActor, SlotTag, EquippedManifest) &&
					EquippedManifest.GetItemTypeTag().IsValid())
				{
					bFoundAny = true;
					break;
				}
			}
			if (!bFoundAny) return false;
		}

		if (Command.TargetInstanceId.IsValid() && EquippedManifest.GetInstanceId() != Command.TargetInstanceId) return false;
		if (DestComp->IsSlotIndexActive(Command.TargetSlotIndex) &&
			!IsValid(DestComp->GetItemAtSlot(Command.TargetSlotIndex)) &&
			DestComp->CanSlotAcceptManifest(Command.TargetSlotIndex, EquippedManifest))
		{
			return true;
		}
		return DestComp->FindFirstEmptySlotForManifest(EquippedManifest) != INDEX_NONE;
	}

	if (Command.CommandType == ENI_InventoryCommandType::Drop ||
		Command.CommandType == ENI_InventoryCommandType::Consume ||
		Command.CommandType == ENI_InventoryCommandType::Equip)
	{
		if (!IsValid(SourceComp)) SourceComp = const_cast<UNI_InventoryBaseComponent*>(this);
		if (!IsValid(TargetComp)) TargetComp = SourceComp;
	}

	if (!IsValid(SourceComp) || !IsValid(TargetComp)) return false;
	if (SourceComp->GetStorageMode() != ENI_InventoryStorageMode::Itemized) return false;
	if (!SourceComp->IsSlotIndexActive(Command.SourceSlotIndex)) return false;

	UNI_InventoryItem* SourceItem = nullptr;
	int32 SourceStackCount = 0;
	if (!SourceComp->GetEffectiveSlotState(Command.SourceSlotIndex, SourceItem, SourceStackCount) || !IsValid(SourceItem) || SourceStackCount <= 0) return false;

	if (Command.TargetInstanceId.IsValid() && SourceItem->GetItemInstanceId() != Command.TargetInstanceId) return false;

	auto SetSlotOverride = [this, &OutPrediction](
		UNI_InventoryBaseComponent* Comp, int32 SlotIndex, UNI_InventoryItem* Item, int32 Count)
	{
		FNI_PredictedSlotOverride Override;
		Override.PredictedItem = Count > 0 ? Item : nullptr;
		Override.PredictedStackCount = FMath::Max(0, Count);
		if (Comp == this)
		{
			OutPrediction.LocalSlotOverrides.Add(SlotIndex, Override);
		}
		else
		{
			OutPrediction.ExternalTargetInventory = Comp;
			OutPrediction.ExternalSlotOverrides.Add(SlotIndex, Override);
		}
	};

	if (Command.CommandType == ENI_InventoryCommandType::Drop)
	{
		if (SourceComp->IsShopInventory()) return false;
		if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnableWorldItemDrop) return false;
		if (Command.Quantity <= 0 || Command.Quantity > SourceStackCount) return false;
		if (SourceItem->GetItemManifest().GetPickupActorClass().IsNull()) return false;

		const int32 Remaining = SourceStackCount - Command.Quantity;
		SetSlotOverride(SourceComp, Command.SourceSlotIndex, Remaining > 0 ? SourceItem : nullptr, Remaining);
		return true;
	}

	if (Command.CommandType == ENI_InventoryCommandType::Consume)
	{
		if (SourceComp->IsShopInventory()) return false;
		if (!UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableItemConsumption) return false;
		const FNI_ConsumableFragment* Consumable = SourceItem->GetItemManifest().GetFragment<FNI_ConsumableFragment>();
		if (!Consumable) return false;
		if (!Consumable->CanConsume(ResolvePlayerControllerOwner())) return false;

		const int32 Remaining = SourceStackCount - 1;
		SetSlotOverride(SourceComp, Command.SourceSlotIndex, Remaining > 0 ? SourceItem : nullptr, Remaining);
		return true;
	}

	if (Command.CommandType == ENI_InventoryCommandType::Equip)
	{
		if (SourceComp->IsShopInventory()) return false;
		if (!UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableEquipmentOperations) return false;

		AActor* EquipActor = nullptr;
		INI_EquipmentProviderInterface* Provider = ResolveEquipmentProviderForActor(nullptr, EquipActor);
		if (!Provider || !IsValid(EquipActor)) return false;

		const FNI_ItemManifest& Manifest = SourceItem->GetItemManifest();
		FGameplayTag ResolvedSlotTag = Command.EquipmentSlotTag;
		FGameplayTag FailTag;
		if (ResolvedSlotTag.IsValid())
		{
			if (!Provider->CanEquipItem(EquipActor, ResolvedSlotTag, Manifest, FailTag)) return false;
		}
		else
		{
			TArray<FGameplayTag> SupportedSlots;
			Provider->GetSupportedEquipmentSlots(EquipActor, SupportedSlots);
			for (const FGameplayTag& CandidateSlot : SupportedSlots)
			{
				FGameplayTag CandidateFail;
				if (Provider->CanEquipItem(EquipActor, CandidateSlot, Manifest, CandidateFail))
				{
					ResolvedSlotTag = CandidateSlot;
					break;
				}
			}
			if (!ResolvedSlotTag.IsValid()) return false;
		}

		const int32 Remaining = SourceStackCount - 1;
		SetSlotOverride(SourceComp, Command.SourceSlotIndex, Remaining > 0 ? SourceItem : nullptr, Remaining);
		return true;
	}

	if (Command.CommandType == ENI_InventoryCommandType::QuickTransfer)
	{
		if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableQuickTransfer) return false;
		if (SourceComp == TargetComp) return false;
		if (TargetComp->GetStorageMode() != ENI_InventoryStorageMode::Itemized) return false;

		if (SourceComp->IsShopInventory() || TargetComp->IsShopInventory()) return CanPreflightShopCommand(Command);

		// 检查目标容器至少能接收 1 个物品（可合堆或存在允许空槽）
		const FNI_ItemManifest& SourceManifest = SourceItem->GetItemManifest();
		if (!TargetComp->CanAcceptManifestAsItem(SourceManifest)) return false;

		int32 SimulatedRemaining = SourceStackCount;
		const int32 TargetSlotCount = TargetComp->GetInventorySlotCount();
		if (SourceItem->IsStackable() && !RequiresSingleInstanceStack(SourceManifest))
		{
			for (int32 SlotIdx = 0; SlotIdx < TargetSlotCount && SimulatedRemaining > 0; ++SlotIdx)
			{
				UNI_InventoryItem* TargetSlotItem = nullptr;
				int32 TargetSlotStack = 0;
				if (!TargetComp->GetEffectiveSlotState(SlotIdx, TargetSlotItem, TargetSlotStack) || !IsValid(TargetSlotItem)) continue;
				if (!TargetSlotItem->IsStackable() || RequiresSingleInstanceStack(TargetSlotItem->GetItemManifest())) continue;
				if (!TargetSlotItem->GetItemManifest().IsStackCompatibleWith(SourceManifest)) continue;

				const int32 Room = FMath::Max(0, TargetSlotItem->GetMaxStackSize() - TargetSlotStack);
				if (Room <= 0) continue;

				const int32 Added = FMath::Min(SimulatedRemaining, Room);
				SetSlotOverride(TargetComp, SlotIdx, TargetSlotItem, TargetSlotStack + Added);
				SimulatedRemaining -= Added;
			}
		}

		if (SimulatedRemaining > 0)
		{
			for (int32 SlotIdx = 0; SlotIdx < TargetSlotCount && SimulatedRemaining > 0; ++SlotIdx)
			{
				UNI_InventoryItem* TargetSlotItem = nullptr;
				int32 TargetSlotStack = 0;
				if (TargetComp->GetEffectiveSlotState(SlotIdx, TargetSlotItem, TargetSlotStack) && IsValid(TargetSlotItem)) continue;
				if (!TargetComp->CanSlotAcceptManifest(SlotIdx, SourceManifest)) continue;

				SetSlotOverride(TargetComp, SlotIdx, SourceItem, SimulatedRemaining);
				SimulatedRemaining = 0;
				break;
			}
		}

		if (SimulatedRemaining == SourceStackCount) return false;

		SetSlotOverride(SourceComp, Command.SourceSlotIndex, SimulatedRemaining > 0 ? SourceItem : nullptr, SimulatedRemaining);
		return true;
	}

	// Move / Split / Merge / Swap
	if (SourceComp->IsShopInventory() || TargetComp->IsShopInventory()) return false;
	if (TargetComp->GetStorageMode() != ENI_InventoryStorageMode::Itemized) return false;
	if (!TargetComp->IsSlotIndexActive(Command.TargetSlotIndex)) return false;
	if (SourceComp == TargetComp && Command.SourceSlotIndex == Command.TargetSlotIndex) return false;
	if (Command.Quantity <= 0 || Command.Quantity > SourceStackCount) return false;

	const FNI_ItemManifest& SourceManifest = SourceItem->GetItemManifest();
	if (!TargetComp->CanSlotAcceptManifest(Command.TargetSlotIndex, SourceManifest)) return false;

	UNI_InventoryItem* TargetItem = nullptr;
	int32 TargetStackCount = 0;
	const bool bTargetHasItem = TargetComp->GetEffectiveSlotState(Command.TargetSlotIndex, TargetItem, TargetStackCount) && IsValid(TargetItem);

	if (Command.CommandType == ENI_InventoryCommandType::Split)
	{
		if (bTargetHasItem || Command.Quantity >= SourceStackCount || !SourceItem->IsStackable() || RequiresSingleInstanceStack(SourceManifest)) return false;
		SetSlotOverride(SourceComp, Command.SourceSlotIndex, SourceItem, SourceStackCount - Command.Quantity);
		SetSlotOverride(TargetComp, Command.TargetSlotIndex, SourceItem, Command.Quantity);
		return true;
	}

	if (!bTargetHasItem)
	{
		const int32 Remaining = SourceStackCount - Command.Quantity;
		SetSlotOverride(SourceComp, Command.SourceSlotIndex, Remaining > 0 ? SourceItem : nullptr, Remaining);
		SetSlotOverride(TargetComp, Command.TargetSlotIndex, SourceItem, Command.Quantity);
		return true;
	}

	if (SourceItem->IsStackable() &&
		TargetItem->IsStackable() &&
		!RequiresSingleInstanceStack(SourceManifest) &&
		!RequiresSingleInstanceStack(TargetItem->GetItemManifest()) &&
		TargetItem->GetItemManifest().IsStackCompatibleWith(SourceManifest))
	{
		const int32 Room = FMath::Max(0, TargetItem->GetMaxStackSize() - TargetStackCount);
		if (Room > 0)
		{
			const int32 MergeCount = FMath::Min(Command.Quantity, Room);
			const int32 Remaining = SourceStackCount - MergeCount;
			SetSlotOverride(SourceComp, Command.SourceSlotIndex, Remaining > 0 ? SourceItem : nullptr, Remaining);
			SetSlotOverride(TargetComp, Command.TargetSlotIndex, TargetItem, TargetStackCount + MergeCount);
			return true;
		}
	}

	// Swap
	if (Command.Quantity != SourceStackCount) return false;
	if (!SourceComp->CanSlotAcceptManifest(Command.SourceSlotIndex, TargetItem->GetItemManifest())) return false;

	SetSlotOverride(SourceComp, Command.SourceSlotIndex, TargetItem, TargetStackCount);
	SetSlotOverride(TargetComp, Command.TargetSlotIndex, SourceItem, SourceStackCount);
	return true;
}

void UNI_InventoryBaseComponent::AddIncomingExternalPrediction(
	const FNI_InventoryCommandId& CommandId,
	const TMap<int32, FNI_PredictedSlotOverride>& SlotOverrides,
	UNI_InventoryBaseComponent* InitiatorInventory)
{
	if (!CommandId.IsValid() || SlotOverrides.IsEmpty()) return;

	for (FNI_IncomingExternalPredictionEntry& Entry : IncomingExternalPredictions)
	{
		if (Entry.CommandId == CommandId)
		{
			Entry.SlotOverrides = SlotOverrides;
			Entry.InitiatorInventory = InitiatorInventory;
			if (IsValid(InitiatorInventory))
			{
				IncomingExternalPredictionInitiators.Add(CommandId, InitiatorInventory);
			}
			return;
		}
	}

	FNI_IncomingExternalPredictionEntry NewEntry;
	NewEntry.CommandId = CommandId;
	NewEntry.InitiatorInventory = InitiatorInventory;
	NewEntry.SlotOverrides = SlotOverrides;
	IncomingExternalPredictions.Add(MoveTemp(NewEntry));
	if (IsValid(InitiatorInventory))
	{
		IncomingExternalPredictionInitiators.Add(CommandId, InitiatorInventory);
	}
}

void UNI_InventoryBaseComponent::RemoveIncomingExternalPrediction(
	const FNI_InventoryCommandId& CommandId)
{
	IncomingExternalPredictionInitiators.Remove(CommandId);
	for (int32 i = IncomingExternalPredictions.Num() - 1; i >= 0; --i)
	{
		if (IncomingExternalPredictions[i].CommandId == CommandId)
		{
			IncomingExternalPredictions.RemoveAt(i);
			break;
		}
	}
}

void UNI_InventoryBaseComponent::ClearIncomingExternalPredictions()
{
	IncomingExternalPredictions.Reset();
	IncomingExternalPredictionInitiators.Reset();
}

bool UNI_InventoryBaseComponent::GetEffectiveSlotState(
	int32 SlotIndex, UNI_InventoryItem*& OutItem, int32& OutStackCount) const
{
	OutItem = GetItemAtSlot(SlotIndex);
	OutStackCount = IsValid(OutItem) ? OutItem->GetTotalStackCount() : 0;

	if (!IncomingExternalPredictions.IsEmpty())
	{
		for (const FNI_IncomingExternalPredictionEntry& Entry : IncomingExternalPredictions)
		{
			if (const FNI_PredictedSlotOverride* Override = Entry.SlotOverrides.Find(SlotIndex))
			{
				OutItem = Override->PredictedItem.Get();
				OutStackCount = IsValid(OutItem) ? FMath::Max(0, Override->PredictedStackCount) : 0;
			}
		}
	}

	if (!PendingPredictions.IsEmpty())
	{
		for (const FNI_PendingCommandPrediction& Pred : PendingPredictions)
		{
			if (const FNI_PredictedSlotOverride* Override = Pred.LocalSlotOverrides.Find(SlotIndex))
			{
				OutItem = Override->PredictedItem.Get();
				OutStackCount = IsValid(OutItem) ? FMath::Max(0, Override->PredictedStackCount) : 0;
			}
		}
	}

	return IsValid(OutItem) && OutStackCount > 0;
}

bool UNI_InventoryBaseComponent::IsSlotPredictionPending(int32 SlotIndex) const
{
	for (const FNI_PendingCommandPrediction& Pred : PendingPredictions)
	{
		if (Pred.LocalSlotOverrides.Contains(SlotIndex)) return true;
	}
	for (const FNI_IncomingExternalPredictionEntry& Entry : IncomingExternalPredictions)
	{
		if (Entry.SlotOverrides.Contains(SlotIndex)) return true;
	}
	return false;
}

void UNI_InventoryBaseComponent::ReconcilePendingPredictions()
{
	if (PendingPredictions.IsEmpty())
	{
		// P1-05: 队列已空时必须先清理超时定时器再早退，避免定时器永久空转泄漏
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(PredictionTimeoutTimerHandle);
		}
		return;
	}

	const double Now = FPlatformTime::Seconds();
	const double TimeoutSeconds = FMath::Max(
		0.5,
		static_cast<double>(UNI_DeveloperSettings::GetActiveConfig().NetworkAndPersistence.ClientPredictionTimeoutSeconds));

	bool bAnyRemoved = false;
	TSet<UNI_InventoryBaseComponent*> AffectedExternalTargets;

	// P1-05: 严格按 FIFO 顺序从队头连续收敛已追平或已超时的预测，防止新预测先被删而旧预测遮盖最新权威态
	int32 PrefixRemoveCount = 0;
	for (int32 i = 0; i < PendingPredictions.Num(); ++i)
	{
		const FNI_PendingCommandPrediction& Pred = PendingPredictions[i];
		const bool bTimedOut = (Now - Pred.ClientTimestamp) >= TimeoutSeconds;

		bool bCaughtUp = false;
		if (Pred.bAckedByServer)
		{
			const bool bLocalCaughtUp = (Pred.ExpectedServerRevision <= 0) || (ServerRevision >= Pred.ExpectedServerRevision);
			bool bExternalCaughtUp = true;
			if (Pred.ExternalTargetInventory.IsValid() && Pred.ExpectedExternalServerRevision > 0)
			{
				bExternalCaughtUp = Pred.ExternalTargetInventory->GetServerRevision() >= Pred.ExpectedExternalServerRevision;
			}
			bCaughtUp = bLocalCaughtUp && bExternalCaughtUp;
		}

		if (bTimedOut || bCaughtUp)
		{
			PrefixRemoveCount = i + 1;
		}
		else
		{
			break;
		}
	}

	if (PrefixRemoveCount > 0)
	{
		for (int32 i = 0; i < PrefixRemoveCount; ++i)
		{
			const FNI_PendingCommandPrediction& RemovedPred = PendingPredictions[i];
			if (UNI_InventoryBaseComponent* ExtTarget = RemovedPred.ExternalTargetInventory.Get(); IsValid(ExtTarget))
			{
				ExtTarget->RemoveIncomingExternalPrediction(RemovedPred.CommandId);
				AffectedExternalTargets.Add(ExtTarget);
			}
		}
		PendingPredictions.RemoveAt(0, PrefixRemoveCount);
		bAnyRemoved = true;
	}

	// 兜底剔除队列尾部已明确超时的过期预测
	for (int32 i = PendingPredictions.Num() - 1; i >= 0; --i)
	{
		if ((Now - PendingPredictions[i].ClientTimestamp) >= TimeoutSeconds)
		{
			const FNI_PendingCommandPrediction RemovedPred = PendingPredictions[i];
			PendingPredictions.RemoveAt(i);
			if (UNI_InventoryBaseComponent* ExtTarget = RemovedPred.ExternalTargetInventory.Get(); IsValid(ExtTarget))
			{
				ExtTarget->RemoveIncomingExternalPrediction(RemovedPred.CommandId);
				AffectedExternalTargets.Add(ExtTarget);
			}
			bAnyRemoved = true;
		}
	}

	if (PendingPredictions.IsEmpty())
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(PredictionTimeoutTimerHandle);
		}
	}

	if (bAnyRemoved)
	{
		for (UNI_InventoryBaseComponent* ExtTarget : AffectedExternalTargets)
		{
			if (IsValid(ExtTarget)) ExtTarget->BroadcastInventoryViewChanged();
		}
		BroadcastInventoryViewChanged();
		BroadcastSelectedHotbarItemChanged();
	}
}

bool UNI_InventoryBaseComponent::Server_DropItem_Validate(
	UNI_InventoryItem* Item, int32 StackCount)
{
	return StackCount > 0 && StackCount <= 1000000;
}

void UNI_InventoryBaseComponent::Server_DropItem_Implementation(
	UNI_InventoryItem* Item, int32 StackCount)
{
	if (!ValidatePlayerOwnedServerRpcCaller()) return;
	if (!CheckServerRpcRateLimit(true)) return;
	if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnableWorldItemDrop) return;
	if (!IsValid(Item) || !ContainsInventoryItem(Item)) return;

	const int32 ClampedCount = FMath::Clamp(StackCount, 1, Item->GetTotalStackCount());
	if (ClampedCount <= 0) return;

	FlushPortableContainersForItem(Item);
	const AActor* SpawnOrigin = ResolveViewerDropSpawnOrigin(this, this);
	if (!SpawnDroppedItemFromOrigin(Item, ClampedCount, SpawnOrigin)) return;

	if (ClampedCount >= Item->GetTotalStackCount())
	{
		FlushAndClosePortableContainersForItem(Item);
		RemoveInventoryItem(Item);
	}
	else
	{
		SetInventoryItemStackCount(Item, Item->GetTotalStackCount() - ClampedCount, true);
	}
	ForceInventoryReplicationUpdate(this);
}

bool UNI_InventoryBaseComponent::CalculateDroppedItemSpawnLocation(
	const AActor* SpawnOrigin, FVector& OutLocation) const
{
	if (!IsValid(SpawnOrigin)) return false;

	const float DistanceScale = FMath::Max(
		0.1f, UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.GlobalDropDistanceScale);
	const float MinDist = FMath::Max(0.0f, DropSpawnDistanceMin * DistanceScale);
	const float MaxDist = FMath::Max(MinDist, DropSpawnDistanceMax * DistanceScale);
	const float DropDistance = FMath::FRandRange(MinDist, MaxDist);
	const float AngleOffset = FMath::FRandRange(DropSpawnAngleMin, DropSpawnAngleMax);

	const FVector OriginLoc = SpawnOrigin->GetActorLocation();
	FVector ForwardDir = SpawnOrigin->GetActorForwardVector();
	ForwardDir.Z = 0.0f;
	if (!ForwardDir.Normalize()) ForwardDir = FVector::ForwardVector;

	const FVector RotatedDir = ForwardDir.RotateAngleAxis(AngleOffset, FVector::UpVector);
	const FVector StartLocation = OriginLoc + FVector(0.0f, 0.0f, RelativeSpawnElevation);
	FVector DesiredLocation = StartLocation + RotatedDir * DropDistance;

	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		OutLocation = DesiredLocation;
		return true;
	}

	// P2-10: 使用 ECC_WorldStatic 球体扫描并忽略所有附着子 Actor，防止穿墙或卡模
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(NI_DropItemTrace), false, SpawnOrigin);
	TArray<AActor*> AttachedActors;
	SpawnOrigin->GetAttachedActors(AttachedActors, true, true);
	QueryParams.AddIgnoredActors(AttachedActors);
	if (const AActor* OwnerActor = GetOwner(); IsValid(OwnerActor) && OwnerActor != SpawnOrigin)
	{
		QueryParams.AddIgnoredActor(OwnerActor);
	}

	constexpr float SweepRadius = 12.0f;
	const FCollisionShape SweepShape = FCollisionShape::MakeSphere(SweepRadius);

	FHitResult WallHit;
	if (World->SweepSingleByChannel(WallHit, StartLocation, DesiredLocation, FQuat::Identity, ECC_WorldStatic, SweepShape, QueryParams))
	{
		DesiredLocation = WallHit.Location + WallHit.ImpactNormal * 6.0f;
	}

	const FVector GroundTraceEnd = DesiredLocation - FVector(0.0f, 0.0f, 500.0f);
	FHitResult GroundHit;
	if (World->SweepSingleByChannel(GroundHit, DesiredLocation, GroundTraceEnd, FQuat::Identity, ECC_WorldStatic, SweepShape, QueryParams))
	{
		OutLocation = GroundHit.Location + FVector(0.0f, 0.0f, 4.0f);
	}
	else
	{
		OutLocation = DesiredLocation;
	}

	return true;
}

bool UNI_InventoryBaseComponent::SpawnDroppedItem(
	UNI_InventoryItem* Item, int32 StackCount)
{
	return SpawnDroppedItemFromOrigin(Item, StackCount, ResolveViewerDropSpawnOrigin(this, this));
}

bool UNI_InventoryBaseComponent::SpawnDroppedItemFromOrigin(
	UNI_InventoryItem* Item, int32 StackCount, const AActor* ExplicitSpawnOrigin)
{
	if (!HasInventoryAuthority() || !IsValid(Item) || StackCount <= 0) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnableWorldItemDrop) return false;

	const AActor* SpawnOrigin = IsValid(ExplicitSpawnOrigin)
		? ExplicitSpawnOrigin
		: ResolveViewerDropSpawnOrigin(this, this);
	if (!IsValid(SpawnOrigin)) return false;

	FVector SpawnLocation = FVector::ZeroVector;
	if (!CalculateDroppedItemSpawnLocation(SpawnOrigin, SpawnLocation)) return false;

	FNI_ItemManifest DropManifest = Item->GetItemManifestSnapshotWithStackCount();
	if (StackCount < Item->GetTotalStackCount())
	{
		// P2-10: 部分丢弃时为掉落副本分配独立 InstanceId，避免与包内剩余堆叠冲突
		DropManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
	}
	DropManifest.SetTotalStackCount(StackCount);

	const FRotator SpawnRotation(0.0f, FMath::FRandRange(0.0f, 360.0f), 0.0f);
	ANI_ItemBaseActor* SpawnedActor = DropManifest.SpawnPickupActor(this, SpawnLocation, SpawnRotation);
	return IsValid(SpawnedActor);
}

bool UNI_InventoryBaseComponent::Server_ConsumeItem_Validate(UNI_InventoryItem* Item)
{
	return true;
}

void UNI_InventoryBaseComponent::Server_ConsumeItem_Implementation(UNI_InventoryItem* Item)
{
	if (!ValidatePlayerOwnedServerRpcCaller()) return;
	if (!CheckServerRpcRateLimit(false)) return;
	if (!UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableItemConsumption) return;
	if (!IsValid(Item) || !ContainsInventoryItem(Item)) return;

	if (ConsumeInventoryItemInternal(this, Item, ResolvePlayerControllerOwner()))
	{
		ForceInventoryReplicationUpdate(this);
	}
}

bool UNI_InventoryBaseComponent::ConsumeInventoryItemInternal(
	UNI_InventoryBaseComponent* SourceInventory,
	UNI_InventoryItem* SourceItem,
	APlayerController* ConsumerPC)
{
	if (!IsValid(SourceInventory) || !SourceInventory->HasInventoryAuthority()) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableItemConsumption) return false;
	if (!IsValid(SourceItem) || !SourceInventory->ContainsInventoryItem(SourceItem)) return false;

	// P3-06: 先刷盘校验，仅在消耗成功且移除物品时关闭便携容器
	SourceInventory->FlushPortableContainersForItem(SourceItem);
	FNI_ItemManifest ManifestCopy = SourceItem->GetItemManifestSnapshotWithStackCount();
	FNI_ConsumableFragment* ConsumableFragment = ManifestCopy.GetMutableFragment<FNI_ConsumableFragment>();
	INI_ItemUseHandlerInterface* ItemUseHandler = ResolveItemUseHandler(SourceInventory->GetOwner(), ConsumerPC);
	AActor* ConsumerUser = IsValid(ConsumerPC) ? static_cast<AActor*>(ConsumerPC) : SourceInventory->GetOwner();

	if (ItemUseHandler)
	{
		if (ConsumableFragment && !ConsumableFragment->CanConsume(ConsumerPC)) return false;

		FGameplayTag FailureTag;
		if (!ItemUseHandler->CanUseItem(ConsumerUser, ManifestCopy, FailureTag)) return false;
		if (!ItemUseHandler->UseItem(ConsumerUser, ManifestCopy, FailureTag)) return false;
	}
	else
	{
		if (!ConsumableFragment) return false;
		if (!ConsumableFragment->CanConsume(ConsumerPC)) return false;
		if (!ConsumableFragment->OnConsume(ConsumerPC)) return false;
	}

	const int32 CurrentStack = SourceItem->GetTotalStackCount();
	if (CurrentStack <= 1)
	{
		SourceInventory->FlushAndClosePortableContainersForItem(SourceItem);
		SourceInventory->RemoveInventoryItem(SourceItem);
	}
	else
	{
		SourceInventory->SetInventoryItemStackCount(SourceItem, CurrentStack - 1, true);
	}

	return true;
}

bool UNI_InventoryBaseComponent::RequestDropItemFromInventory(
	UNI_InventoryBaseComponent* SourceInventory, int32 SourceSlotIndex, int32 StackCount)
{
	if (!IsValid(SourceInventory) || SourceInventory->IsShopInventory() || StackCount <= 0) return false;
	if (!SourceInventory->IsSlotIndexActive(SourceSlotIndex)) return false;

	UNI_InventoryItem* SourceItem = nullptr;
	int32 EffectiveStack = 0;
	if (!SourceInventory->GetEffectiveSlotState(SourceSlotIndex, SourceItem, EffectiveStack) || !IsValid(SourceItem) || EffectiveStack <= 0) return false;

	FNI_InventoryCommand Command;
	Command.CommandType = ENI_InventoryCommandType::Drop;
	Command.SourceSide = ResolveInteractionSide(SourceInventory);
	Command.TargetSide = Command.SourceSide;
	Command.SourceInventoryId = SourceInventory->GetResolvedInventoryPersistentId();
	Command.TargetInventoryId = Command.SourceInventoryId;
	Command.SourceSlotIndex = SourceSlotIndex;
	Command.TargetSlotIndex = SourceSlotIndex;
	Command.Quantity = FMath::Clamp(StackCount, 1, EffectiveStack);
	Command.TargetInstanceId = SourceItem->GetItemInstanceId();
	return SubmitInventoryCommand(Command);
}

bool UNI_InventoryBaseComponent::RequestConsumeItemFromInventory(
	UNI_InventoryBaseComponent* SourceInventory, int32 SourceSlotIndex)
{
	if (!IsValid(SourceInventory) || SourceInventory->IsShopInventory() || !SourceInventory->IsSlotIndexActive(SourceSlotIndex)) return false;

	UNI_InventoryItem* SourceItem = nullptr;
	int32 EffectiveStack = 0;
	if (!SourceInventory->GetEffectiveSlotState(SourceSlotIndex, SourceItem, EffectiveStack) || !IsValid(SourceItem) || EffectiveStack <= 0) return false;

	FNI_InventoryCommand Command;
	Command.CommandType = ENI_InventoryCommandType::Consume;
	Command.SourceSide = ResolveInteractionSide(SourceInventory);
	Command.TargetSide = Command.SourceSide;
	Command.SourceInventoryId = SourceInventory->GetResolvedInventoryPersistentId();
	Command.TargetInventoryId = Command.SourceInventoryId;
	Command.SourceSlotIndex = SourceSlotIndex;
	Command.TargetSlotIndex = SourceSlotIndex;
	Command.Quantity = 1;
	Command.TargetInstanceId = SourceItem->GetItemInstanceId();
	return SubmitInventoryCommand(Command);
}

bool UNI_InventoryBaseComponent::TryPlaceItemIntoEmptySlot(
	UNI_InventoryBaseComponent* SourceInventory, UNI_InventoryItem* SourceItem,
	UNI_InventoryBaseComponent* TargetInventory, int32 TargetSlotIndex, int32 StackCount)
{
	if (!IsValid(SourceInventory) || !IsValid(TargetInventory) || !IsValid(SourceItem)) return false;
	if (!SourceInventory->HasInventoryAuthority() || !TargetInventory->HasInventoryAuthority()) return false;
	if (!TargetInventory->IsSlotIndexActive(TargetSlotIndex)) return false;
	if (IsValid(TargetInventory->GetItemAtSlot(TargetSlotIndex))) return false;
	if (StackCount <= 0 || StackCount > SourceItem->GetTotalStackCount()) return false;

	const FNI_ItemManifest& SourceManifest = SourceItem->GetItemManifest();
	if (!TargetInventory->CanSlotAcceptManifest(TargetSlotIndex, SourceManifest)) return false;

	if (SourceInventory == TargetInventory && StackCount == SourceItem->GetTotalStackCount())
	{
		SourceInventory->SetInventoryItemSlotIndex(SourceItem, TargetSlotIndex, true);
		return true;
	}

	const bool bMovingWholeStack = (StackCount == SourceItem->GetTotalStackCount());
	if (bMovingWholeStack && SourceInventory != TargetInventory)
	{
		SourceInventory->FlushPortableContainersForItem(SourceItem);
	}

	FNI_ItemManifest NewManifest = SourceItem->GetItemManifestSnapshotWithStackCount();
	if (!bMovingWholeStack)
	{
		NewManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
	}
	NewManifest.SetTotalStackCount(StackCount);

	UNI_InventoryItem* CreatedItem = TargetInventory->CreateItemCopyAtSlot(NewManifest, StackCount, TargetSlotIndex);
	if (!IsValid(CreatedItem)) return false;

	if (bMovingWholeStack)
	{
		SourceInventory->FlushAndClosePortableContainersForItem(SourceItem);
		SourceInventory->RemoveInventoryItem(SourceItem);
	}
	else
	{
		SourceInventory->SetInventoryItemStackCount(SourceItem, SourceItem->GetTotalStackCount() - StackCount, true);
	}

	return true;
}

bool UNI_InventoryBaseComponent::TryMergeItemStacks(
	UNI_InventoryBaseComponent* SourceInventory, UNI_InventoryItem* SourceItem,
	UNI_InventoryBaseComponent* TargetInventory, UNI_InventoryItem* TargetItem, int32 StackCount)
{
	if (!IsValid(SourceInventory) || !IsValid(TargetInventory) || !IsValid(SourceItem) || !IsValid(TargetItem)) return false;
	if (!SourceInventory->HasInventoryAuthority() || !TargetInventory->HasInventoryAuthority()) return false;
	if (SourceItem == TargetItem || StackCount <= 0) return false;
	if (!SourceItem->IsStackable() || !TargetItem->IsStackable()) return false;
	if (RequiresSingleInstanceStack(SourceItem->GetItemManifest()) || RequiresSingleInstanceStack(TargetItem->GetItemManifest())) return false;
	if (!TargetItem->GetItemManifest().IsStackCompatibleWith(SourceItem->GetItemManifest())) return false;

	const int32 AvailableRoom = FMath::Max(0, TargetItem->GetMaxStackSize() - TargetItem->GetTotalStackCount());
	const int32 TransferCount = FMath::Min3(StackCount, SourceItem->GetTotalStackCount(), AvailableRoom);
	if (TransferCount <= 0) return false;

	TargetInventory->SetInventoryItemStackCount(TargetItem, TargetItem->GetTotalStackCount() + TransferCount, true);
	if (TransferCount >= SourceItem->GetTotalStackCount())
	{
		SourceInventory->FlushAndClosePortableContainersForItem(SourceItem);
		SourceInventory->RemoveInventoryItem(SourceItem);
	}
	else
	{
		SourceInventory->SetInventoryItemStackCount(SourceItem, SourceItem->GetTotalStackCount() - TransferCount, true);
	}

	return true;
}

bool UNI_InventoryBaseComponent::TrySwapItems(
	UNI_InventoryBaseComponent* SourceInventory, UNI_InventoryItem* SourceItem,
	UNI_InventoryBaseComponent* TargetInventory, UNI_InventoryItem* TargetItem)
{
	if (!IsValid(SourceInventory) || !IsValid(TargetInventory) || !IsValid(SourceItem) || !IsValid(TargetItem)) return false;
	if (!SourceInventory->HasInventoryAuthority() || !TargetInventory->HasInventoryAuthority()) return false;
	if (SourceItem == TargetItem) return false;

	const int32 SourceSlot = SourceItem->GetSlotIndex();
	const int32 TargetSlot = TargetItem->GetSlotIndex();
	if (!SourceInventory->IsSlotIndexActive(SourceSlot) || !TargetInventory->IsSlotIndexActive(TargetSlot)) return false;

	if (SourceInventory != TargetInventory)
	{
		SourceInventory->FlushPortableContainersForItem(SourceItem);
		TargetInventory->FlushPortableContainersForItem(TargetItem);
	}

	if (!TargetInventory->CanSlotAcceptManifest(TargetSlot, SourceItem->GetItemManifest()) || !SourceInventory->CanSlotAcceptManifest(SourceSlot, TargetItem->GetItemManifest())) return false;

	if (SourceInventory == TargetInventory)
	{
		FScopedRevisionBatcher Batcher(SourceInventory);
		SourceInventory->SetInventoryItemSlotIndex(SourceItem, TargetSlot, false);
		SourceInventory->SetInventoryItemSlotIndex(TargetItem, SourceSlot, false);
		SourceInventory->RebuildSlotAndInstanceIndex();
		Batcher.Commit();
		SourceInventory->BroadcastInventoryViewChanged();
		if (SourceSlot == SourceInventory->SelectedHotbarIndex || TargetSlot == SourceInventory->SelectedHotbarIndex)
		{
			SourceInventory->BroadcastSelectedHotbarItemChanged();
		}
		return true;
	}

	FScopedRevisionBatcher SourceBatcher(SourceInventory);
	FScopedRevisionBatcher TargetBatcher(TargetInventory);

	const FNI_ItemManifest SourceManifest = SourceItem->GetItemManifestSnapshotWithStackCount();
	const int32 SourceCount = SourceItem->GetTotalStackCount();
	const FNI_ItemManifest TargetManifest = TargetItem->GetItemManifestSnapshotWithStackCount();
	const int32 TargetCount = TargetItem->GetTotalStackCount();

	SourceInventory->FlushAndClosePortableContainersForItem(SourceItem);
	TargetInventory->FlushAndClosePortableContainersForItem(TargetItem);
	SourceInventory->RemoveInventoryItem(SourceItem);
	TargetInventory->RemoveInventoryItem(TargetItem);

	TargetInventory->CreateItemCopyAtSlot(SourceManifest, SourceCount, TargetSlot);
	SourceInventory->CreateItemCopyAtSlot(TargetManifest, TargetCount, SourceSlot);

	SourceBatcher.Commit();
	TargetBatcher.Commit();
	return true;
}

FNI_InventoryTransactionResult UNI_InventoryBaseComponent::MakeTransactionResult(
	ENI_InventoryTransactionType TransactionType,
	ENI_InventoryTransactionFailureReason FailureReason,
	const UNI_InventoryItem* Item, int32 RequestedStackCount,
	int32 ChangedStackCount, int32 UnitPrice, int32 TotalPrice) const
{
	FNI_InventoryTransactionResult Result;
	Result.bSuccess = (FailureReason == ENI_InventoryTransactionFailureReason::None);
	Result.TransactionType = TransactionType;
	Result.FailureReason = FailureReason;
	Result.ItemTag = IsValid(Item) ? Item->GetItemTypeTag() : FGameplayTag::EmptyTag;
	Result.RequestedStackCount = RequestedStackCount;
	Result.ChangedStackCount = ChangedStackCount;
	Result.UnitPrice = UnitPrice;
	Result.TotalPrice = TotalPrice;
	Result.ServerRevision = ServerRevision;
	Result.bRollbackHint = !Result.bSuccess;
	return Result;
}

ENI_InventoryTransactionType UNI_InventoryBaseComponent::ResolveTransactionType(
	const UNI_InventoryBaseComponent* SourceInventory,
	const UNI_InventoryBaseComponent* TargetInventory) const
{
	if (IsValid(SourceInventory) && SourceInventory->IsShopInventory()) return ENI_InventoryTransactionType::Buy;
	if (IsValid(TargetInventory) && TargetInventory->IsShopInventory()) return ENI_InventoryTransactionType::Sell;
	return ENI_InventoryTransactionType::Move;
}

bool UNI_InventoryBaseComponent::IsItemNonSellable(
	const UObject* WorldContextObject, const UNI_InventoryItem* Item)
{
	if (!IsValid(Item)) return true;

	int32 BuyPrice = 0;
	int32 SellPrice = 0;
	ResolveSingleDirectionPrice(WorldContextObject, Item, true, BuyPrice);
	ResolveSingleDirectionPrice(WorldContextObject, Item, false, SellPrice);
	return BuyPrice <= 0 && SellPrice <= 0;
}

bool UNI_InventoryBaseComponent::IsItemSellableToShop(const UNI_InventoryItem* Item) const
{
	if (!IsValid(Item)) return false;
	if (IsItemNonSellable(this, Item)) return false;

	// P1-40: 硬性拒绝向商店出售非空便携容器物品（必须先清空背包）
	if (const FNI_ContainerFragment* ContainerFrag = Item->GetItemManifest().GetFragment<FNI_ContainerFragment>(); ContainerFrag && ContainerFrag->HasStoredInventory()) return false;

	if (IsShopInventory())
	{
		if (!bShopCanBuyFromPlayers) return false;
		const int32 SellPrice = ResolveTransactionUnitPrice(Item, false);
		if (SellPrice <= 0 && !bAllowZeroPriceSale) return false;
	}

	return true;
}

int32 UNI_InventoryBaseComponent::ResolveTransactionUnitPrice(
	const UNI_InventoryItem* Item, bool bBuyingFromShop) const
{
	int32 RawPrice = 0;
	if (!ResolveSingleDirectionPrice(this, Item, bBuyingFromShop, RawPrice)) return 0;
	if (RawPrice <= 0) return 0;

	const FNI_ShopAndEconomyFeatureConfig& ShopConfig =
		UNI_DeveloperSettings::GetActiveConfig().ShopAndEconomy;
	const float PriceScale = FMath::Max(
		0.0f, bBuyingFromShop ? ShopConfig.GlobalShopBuyPriceScale : ShopConfig.GlobalShopSellPriceScale);
	if (FMath::IsNearlyEqual(PriceScale, 1.0f)) return RawPrice;

	const double Scaled = static_cast<double>(RawPrice) * static_cast<double>(PriceScale);
	return static_cast<int32>(FMath::Clamp<int64>(FMath::RoundToInt64(Scaled), 0, MAX_int32));
}

bool UNI_InventoryBaseComponent::CanBuyerPurchaseFromShopSlot(
	const UNI_InventoryBaseComponent* ShopInventory, int32 ShopSlotIndex,
	int32 Quantity, ENI_InventoryTransactionFailureReason& OutFailureReason,
	int32& OutUnitPrice) const
{
	OutFailureReason = ENI_InventoryTransactionFailureReason::None;
	OutUnitPrice = 0;

	if (!UNI_DeveloperSettings::GetActiveConfig().ShopAndEconomy.bEnableShopTransactions)
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::ShopDoesNotSell;
		return false;
	}
	if (!IsValid(ShopInventory) || !ShopInventory->IsShopInventory())
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::InvalidShop;
		return false;
	}
	if (!ShopInventory->CanShopSellToPlayers())
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::ShopDoesNotSell;
		return false;
	}
	if (!ShopInventory->IsSlotIndexActive(ShopSlotIndex))
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::InvalidSlot;
		return false;
	}

	const UNI_InventoryItem* ShopItem = ShopInventory->GetItemAtSlot(ShopSlotIndex);
	if (!IsValid(ShopItem))
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::InvalidItem;
		return false;
	}
	if (Quantity <= 0)
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::InvalidQuantity;
		return false;
	}

	if (IsItemNonSellable(this, ShopItem))
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::NonSellable;
		return false;
	}

	OutUnitPrice = ShopInventory->GetEffectiveShopUnitPrice(ShopItem, true, GetOwner());
	if (OutUnitPrice <= 0 && !ShopInventory->IsAllowFreePurchase())
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::NoBuyPrice;
		return false;
	}

	const int32 EffectiveQty = ShopInventory->DoesShopHaveInfiniteStock()
		? Quantity
		: FMath::Min(Quantity, ShopItem->GetTotalStackCount());
	if (EffectiveQty <= 0)
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::InvalidQuantity;
		return false;
	}

	const int32 TotalPrice = CalculateTransactionTotal(OutUnitPrice, EffectiveQty);
	if (TotalPrice < 0 || Money < TotalPrice)
	{
		OutFailureReason = ENI_InventoryTransactionFailureReason::InsufficientFunds;
		return false;
	}

	return true;
}

void UNI_InventoryBaseComponent::NotifyRejectedShopPreview(
	ENI_InventoryTransactionType TransactionType,
	ENI_InventoryTransactionFailureReason FailureReason,
	const UNI_InventoryItem* Item, int32 RequestedStackCount, int32 UnitPrice)
{
	const int32 TotalPrice = CalculateTransactionTotal(UnitPrice, RequestedStackCount);
	const FNI_InventoryTransactionResult Result = MakeTransactionResult(
		TransactionType, FailureReason, Item, RequestedStackCount, 0, UnitPrice, TotalPrice);
	OnInventoryTransactionCompleted.Broadcast(Result);
}

int32 UNI_InventoryBaseComponent::CalculateTransactionTotal(
	int32 UnitPrice, int32 StackCount) const
{
	if (UnitPrice <= 0 || StackCount <= 0) return 0;

	const int64 Total64 = static_cast<int64>(UnitPrice) * static_cast<int64>(StackCount);
	return static_cast<int32>(FMath::Clamp<int64>(Total64, 0, MAX_int32));
}

int32 UNI_InventoryBaseComponent::CalculateAcceptedItemTransferCount(
	const UNI_InventoryItem* SourceItem,
	const UNI_InventoryBaseComponent* TargetInventory,
	int32 TargetSlotIndex, int32 DesiredStackCount) const
{
	if (!IsValid(SourceItem) || !IsValid(TargetInventory) || DesiredStackCount <= 0) return 0;
	if (!TargetInventory->IsSlotIndexActive(TargetSlotIndex)) return 0;

	const FNI_ItemManifest& SourceManifest = SourceItem->GetItemManifest();
	if (!TargetInventory->CanSlotAcceptManifest(TargetSlotIndex, SourceManifest)) return 0;

	const UNI_InventoryItem* TargetItem = TargetInventory->GetItemAtSlot(TargetSlotIndex);
	if (!IsValid(TargetItem)) return FMath::Min(DesiredStackCount, FMath::Max(1, SourceItem->GetMaxStackSize()));

	if (!SourceItem->IsStackable() || !TargetItem->IsStackable()) return 0;
	if (RequiresSingleInstanceStack(SourceManifest) || RequiresSingleInstanceStack(TargetItem->GetItemManifest())) return 0;
	if (!TargetItem->GetItemManifest().IsStackCompatibleWith(SourceManifest)) return 0;

	const int32 Room = FMath::Max(0, TargetItem->GetMaxStackSize() - TargetItem->GetTotalStackCount());
	return FMath::Min(DesiredStackCount, Room);
}

bool UNI_InventoryBaseComponent::AddItemCopyOrMergeIntoSlot(
	UNI_InventoryItem* SourceItem,
	UNI_InventoryBaseComponent* TargetInventory,
	int32 TargetSlotIndex, int32 StackCount)
{
	if (!IsValid(SourceItem) || !IsValid(TargetInventory) || StackCount <= 0) return false;
	if (!TargetInventory->HasInventoryAuthority() || !TargetInventory->IsSlotIndexActive(TargetSlotIndex)) return false;

	const FNI_ItemManifest& SourceManifest = SourceItem->GetItemManifest();
	if (!TargetInventory->CanSlotAcceptManifest(TargetSlotIndex, SourceManifest)) return false;

	if (UNI_InventoryItem* TargetItem = TargetInventory->GetItemAtSlot(TargetSlotIndex); IsValid(TargetItem))
	{
		if (!SourceItem->IsStackable() || !TargetItem->IsStackable()) return false;
		if (RequiresSingleInstanceStack(SourceManifest) || RequiresSingleInstanceStack(TargetItem->GetItemManifest())) return false;
		if (!TargetItem->GetItemManifest().IsStackCompatibleWith(SourceManifest)) return false;

		const int32 Room = FMath::Max(0, TargetItem->GetMaxStackSize() - TargetItem->GetTotalStackCount());
		if (Room < StackCount) return false;

		TargetInventory->SetInventoryItemStackCount(TargetItem, TargetItem->GetTotalStackCount() + StackCount, true);
		return true;
	}

	FNI_ItemManifest CopyManifest = SourceItem->GetItemManifestSnapshotWithStackCount();
	CopyManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
	CopyManifest.SetTotalStackCount(StackCount);
	return IsValid(TargetInventory->CreateItemCopyAtSlot(CopyManifest, StackCount, TargetSlotIndex));
}

void UNI_InventoryBaseComponent::RemoveItemStackForTransaction(
	UNI_InventoryBaseComponent* SourceInventory,
	UNI_InventoryItem* SourceItem, int32 StackCount)
{
	if (!IsValid(SourceInventory) || !IsValid(SourceItem) || StackCount <= 0) return;

	const int32 CurrentStack = SourceItem->GetTotalStackCount();
	if (StackCount >= CurrentStack)
	{
		SourceInventory->FlushAndClosePortableContainersForItem(SourceItem);
		SourceInventory->RemoveInventoryItem(SourceItem);
	}
	else
	{
		SourceInventory->SetInventoryItemStackCount(SourceItem, CurrentStack - StackCount, true);
	}
}

FNI_InventoryTransactionResult UNI_InventoryBaseComponent::TryExecuteShopPurchase(
	const FNI_InventoryTransactionRequest& Request,
	UNI_InventoryItem* SourceItem, int32 ClampedStackCount)
{
	UNI_InventoryBaseComponent* ShopInventory = Request.SourceInventory;
	UNI_InventoryBaseComponent* BuyerInventory = Request.TargetInventory;
	if (!IsValid(ShopInventory) || !IsValid(BuyerInventory) || !IsValid(SourceItem))
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Buy,
			ENI_InventoryTransactionFailureReason::InvalidInventory,
			SourceItem, Request.StackCount, 0, 0, 0);
	}

	ENI_InventoryTransactionFailureReason PreflightFailure = ENI_InventoryTransactionFailureReason::None;
	int32 UnitPrice = 0;
	if (!BuyerInventory->CanBuyerPurchaseFromShopSlot(
			ShopInventory, Request.SourceSlotIndex, ClampedStackCount, PreflightFailure, UnitPrice))
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Buy,
			PreflightFailure,
			SourceItem, Request.StackCount, 0, UnitPrice, 0);
	}

	int32 TargetSlot = Request.TargetSlotIndex;
	if (TargetSlot == INDEX_NONE)
	{
		TargetSlot = BuyerInventory->FindFirstEmptySlotForManifest(SourceItem->GetItemManifest());
		if (TargetSlot == INDEX_NONE)
		{
			return MakeTransactionResult(
				ENI_InventoryTransactionType::Buy,
				ENI_InventoryTransactionFailureReason::NoRoom,
				SourceItem, Request.StackCount, 0, UnitPrice, 0);
		}
	}
	else if (!BuyerInventory->IsSlotIndexActive(TargetSlot))
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Buy,
			ENI_InventoryTransactionFailureReason::InvalidSlot,
			SourceItem, Request.StackCount, 0, UnitPrice, 0);
	}

	const int32 AcceptedCount = CalculateAcceptedItemTransferCount(
		SourceItem, BuyerInventory, TargetSlot, ClampedStackCount);
	if (AcceptedCount <= 0)
	{
		const bool bFilterBlocked = !BuyerInventory->CanSlotAcceptManifest(TargetSlot, SourceItem->GetItemManifest());
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Buy,
			bFilterBlocked ? ENI_InventoryTransactionFailureReason::SlotFilterRejected : ENI_InventoryTransactionFailureReason::NoRoom,
			SourceItem, Request.StackCount, 0, UnitPrice, 0);
	}

	int32 FinalBuyCount = AcceptedCount;
	if (UnitPrice > 0)
	{
		const int32 MaxAffordable = BuyerInventory->GetMoney() / UnitPrice;
		if (MaxAffordable <= 0)
		{
			return MakeTransactionResult(
				ENI_InventoryTransactionType::Buy,
				ENI_InventoryTransactionFailureReason::InsufficientFunds,
				SourceItem, Request.StackCount, 0, UnitPrice, 0);
		}
		FinalBuyCount = FMath::Min(AcceptedCount, MaxAffordable);
	}

	const int32 TotalPrice = CalculateTransactionTotal(UnitPrice, FinalBuyCount);
	if (BuyerInventory->GetMoney() < TotalPrice)
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Buy,
			ENI_InventoryTransactionFailureReason::InsufficientFunds,
			SourceItem, Request.StackCount, 0, UnitPrice, TotalPrice);
	}

	FScopedRevisionBatcher BuyerBatcher(BuyerInventory);
	FScopedRevisionBatcher ShopBatcher(ShopInventory);

	if (!AddItemCopyOrMergeIntoSlot(SourceItem, BuyerInventory, TargetSlot, FinalBuyCount))
	{
		BuyerBatcher.DiscardRevisionIncrement();
		ShopBatcher.DiscardRevisionIncrement();
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Buy,
			ENI_InventoryTransactionFailureReason::NoRoom,
			SourceItem, Request.StackCount, 0, UnitPrice, 0);
	}

	if (TotalPrice > 0)
	{
		BuyerInventory->ConsumeMoneyInternal(TotalPrice);
		// P2-07: 使用饱和加法防止商店钱包溢出回绕清零
		ShopInventory->SetMoneyInternal(SaturatingAddInt32(ShopInventory->GetMoney(), TotalPrice));
	}

	if (!ShopInventory->DoesShopHaveInfiniteStock())
	{
		RemoveItemStackForTransaction(ShopInventory, SourceItem, FinalBuyCount);
	}

	BuyerBatcher.Commit();
	ShopBatcher.Commit();
	return MakeTransactionResult(
		ENI_InventoryTransactionType::Buy,
		ENI_InventoryTransactionFailureReason::None,
		SourceItem, Request.StackCount, FinalBuyCount, UnitPrice, TotalPrice);
}

FNI_InventoryTransactionResult UNI_InventoryBaseComponent::TryExecuteShopSale(
	const FNI_InventoryTransactionRequest& Request,
	UNI_InventoryItem* SourceItem, int32 ClampedStackCount)
{
	UNI_InventoryBaseComponent* SellerInventory = Request.SourceInventory;
	UNI_InventoryBaseComponent* ShopInventory = Request.TargetInventory;
	if (!IsValid(SellerInventory) || !IsValid(ShopInventory) || !IsValid(SourceItem))
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Sell,
			ENI_InventoryTransactionFailureReason::InvalidInventory,
			SourceItem, Request.StackCount, 0, 0, 0);
	}

	if (!UNI_DeveloperSettings::GetActiveConfig().ShopAndEconomy.bEnableShopTransactions ||
		!ShopInventory->CanShopBuyFromPlayers())
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Sell,
			ENI_InventoryTransactionFailureReason::ShopDoesNotBuy,
			SourceItem, Request.StackCount, 0, 0, 0);
	}

	// P1-40: 先刷盘便携容器，再硬性拒绝出售非空便携容器物品
	SellerInventory->FlushPortableContainersForItem(SourceItem);
	if (const FNI_ContainerFragment* ContainerFrag = SourceItem->GetItemManifest().GetFragment<FNI_ContainerFragment>();
		ContainerFrag && ContainerFrag->HasStoredInventory())
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Sell,
			ENI_InventoryTransactionFailureReason::NonSellable,
			SourceItem, Request.StackCount, 0, 0, 0);
	}

	if (IsItemNonSellable(this, SourceItem))
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Sell,
			ENI_InventoryTransactionFailureReason::NonSellable,
			SourceItem, Request.StackCount, 0, 0, 0);
	}

	const int32 UnitPrice = ShopInventory->GetEffectiveShopUnitPrice(SourceItem, false, SellerInventory->GetOwner());
	if (UnitPrice <= 0 && !ShopInventory->IsAllowZeroPriceSale())
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Sell,
			ENI_InventoryTransactionFailureReason::NoSellPrice,
			SourceItem, Request.StackCount, 0, 0, 0);
	}

	int32 FinalSellCount = ClampedStackCount;
	if (ShopInventory->DoesShopRequireMoneyToBuyFromPlayers() && UnitPrice > 0)
	{
		const int32 MaxShopAfford = ShopInventory->GetMoney() / UnitPrice;
		if (MaxShopAfford <= 0)
		{
			return MakeTransactionResult(
				ENI_InventoryTransactionType::Sell,
				ENI_InventoryTransactionFailureReason::MerchantInsufficientFunds,
				SourceItem, Request.StackCount, 0, UnitPrice, 0);
		}
		FinalSellCount = FMath::Min(FinalSellCount, MaxShopAfford);
	}

	// P1-40: 禁止无限库存商店将含可变实例状态的有状态容器回购上架
	const bool bShouldStoreInShop = ShopInventory->DoesShopStorePurchasedItems() &&
		!(ShopInventory->DoesShopHaveInfiniteStock() &&
		  (SourceItem->GetItemManifest().GetFragment<FNI_ContainerFragment>() != nullptr ||
		   HasPerInstanceItemState(SourceItem->GetItemManifest())));

	int32 ResolvedShopSlot = Request.TargetSlotIndex;
	if (bShouldStoreInShop)
	{
		if (ResolvedShopSlot != INDEX_NONE)
		{
			const int32 AcceptedAtRequested = CalculateAcceptedItemTransferCount(
				SourceItem, ShopInventory, ResolvedShopSlot, FinalSellCount);
			if (AcceptedAtRequested > 0)
			{
				FinalSellCount = AcceptedAtRequested;
			}
			else
			{
				ResolvedShopSlot = ShopInventory->FindFirstEmptySlotForManifest(SourceItem->GetItemManifest());
			}
		}
		else
		{
			ResolvedShopSlot = ShopInventory->FindFirstEmptySlotForManifest(SourceItem->GetItemManifest());
		}

		if (ResolvedShopSlot == INDEX_NONE)
		{
			return MakeTransactionResult(
				ENI_InventoryTransactionType::Sell,
				ENI_InventoryTransactionFailureReason::NoRoom,
				SourceItem, Request.StackCount, 0, UnitPrice, 0);
		}
	}

	const int32 TotalPrice = CalculateTransactionTotal(UnitPrice, FinalSellCount);
	if (ShopInventory->DoesShopRequireMoneyToBuyFromPlayers() && ShopInventory->GetMoney() < TotalPrice)
	{
		return MakeTransactionResult(
			ENI_InventoryTransactionType::Sell,
			ENI_InventoryTransactionFailureReason::MerchantInsufficientFunds,
			SourceItem, Request.StackCount, 0, UnitPrice, TotalPrice);
	}

	FScopedRevisionBatcher SellerBatcher(SellerInventory);
	FScopedRevisionBatcher ShopBatcher(ShopInventory);

	if (bShouldStoreInShop)
	{
		if (!AddItemCopyOrMergeIntoSlot(SourceItem, ShopInventory, ResolvedShopSlot, FinalSellCount))
		{
			SellerBatcher.DiscardRevisionIncrement();
			ShopBatcher.DiscardRevisionIncrement();
			return MakeTransactionResult(
				ENI_InventoryTransactionType::Sell,
				ENI_InventoryTransactionFailureReason::NoRoom,
				SourceItem, Request.StackCount, 0, UnitPrice, 0);
		}
	}

	if (TotalPrice > 0)
	{
		if (ShopInventory->DoesShopRequireMoneyToBuyFromPlayers())
		{
			ShopInventory->ConsumeMoneyInternal(TotalPrice);
		}
		// P2-07: 使用饱和加法防止玩家钱包溢出回绕清零
		SellerInventory->SetMoneyInternal(SaturatingAddInt32(SellerInventory->GetMoney(), TotalPrice));
	}

	RemoveItemStackForTransaction(SellerInventory, SourceItem, FinalSellCount);

	SellerBatcher.Commit();
	ShopBatcher.Commit();
	return MakeTransactionResult(
		ENI_InventoryTransactionType::Sell,
		ENI_InventoryTransactionFailureReason::None,
		SourceItem, Request.StackCount, FinalSellCount, UnitPrice, TotalPrice);
}

bool UNI_InventoryBaseComponent::TryMoveOrTransferItem(
	UNI_InventoryBaseComponent* SourceInventory, int32 SourceSlotIndex,
	UNI_InventoryBaseComponent* TargetInventory, int32 TargetSlotIndex,
	int32 StackCount)
{
	FNI_InventoryTransactionRequest Request;
	Request.SourceInventory = SourceInventory;
	Request.SourceSlotIndex = SourceSlotIndex;
	Request.TargetInventory = TargetInventory;
	Request.TargetSlotIndex = TargetSlotIndex;
	Request.StackCount = StackCount;
	return ExecuteInventoryTransaction(Request).bSuccess;
}

bool UNI_InventoryBaseComponent::RequestQuickTransferItem(
	UNI_InventoryBaseComponent* SourceInventory, int32 SourceSlotIndex)
{
	if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableQuickTransfer) return false;
	if (!IsValid(SourceInventory) || !SourceInventory->IsSlotIndexActive(SourceSlotIndex)) return false;

	UNI_InventoryBaseComponent* TargetInventory = (SourceInventory == this)
		? GetActiveInteractionTargetInventory()
		: this;
	if (!IsValid(TargetInventory) || TargetInventory == SourceInventory) return false;

	UNI_InventoryItem* SourceItem = nullptr;
	int32 EffectiveStack = 0;
	if (!SourceInventory->GetEffectiveSlotState(SourceSlotIndex, SourceItem, EffectiveStack) || !IsValid(SourceItem) || EffectiveStack <= 0) return false;

	FNI_InventoryCommand Command;
	Command.CommandType = ENI_InventoryCommandType::QuickTransfer;
	Command.SourceSide = ResolveInteractionSide(SourceInventory);
	Command.TargetSide = ResolveInteractionSide(TargetInventory);
	Command.SourceInventoryId = SourceInventory->GetResolvedInventoryPersistentId();
	Command.TargetInventoryId = TargetInventory->GetResolvedInventoryPersistentId();
	Command.TargetInventory = TargetInventory;
	Command.SourceSlotIndex = SourceSlotIndex;
	Command.TargetSlotIndex = INDEX_NONE;
	Command.Quantity = EffectiveStack;
	Command.TargetInstanceId = SourceItem->GetItemInstanceId();
	return SubmitInventoryCommand(Command);
}

bool UNI_InventoryBaseComponent::ExecuteQuickTransfer(
	UNI_InventoryBaseComponent* SourceInventory, int32 SourceSlotIndex,
	UNI_InventoryBaseComponent* TargetInventory,
	int32* OutTransferredCount,
	ENI_InventoryTransactionFailureReason* OutFailureReason)
{
	if (OutTransferredCount) *OutTransferredCount = 0;
	if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::None;

	if (!HasInventoryAuthority())
	{
		if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::NoAuthority;
		return false;
	}
	if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableQuickTransfer)
	{
		if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::CommandTypeUnsupported;
		return false;
	}
	if (!IsValid(SourceInventory) || !IsValid(TargetInventory) || SourceInventory == TargetInventory)
	{
		if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::InvalidInventory;
		return false;
	}
	if (SourceInventory->GetStorageMode() != ENI_InventoryStorageMode::Itemized ||
		TargetInventory->GetStorageMode() != ENI_InventoryStorageMode::Itemized)
	{
		if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::UnsupportedStorageMode;
		return false;
	}
	if (!SourceInventory->IsSlotIndexActive(SourceSlotIndex))
	{
		if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::InvalidSlot;
		return false;
	}

	UNI_InventoryItem* SourceItem = SourceInventory->GetItemAtSlot(SourceSlotIndex);
	if (!IsValid(SourceItem))
	{
		if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::InvalidItem;
		return false;
	}

	const bool bBuyingFromShop = SourceInventory->IsShopInventory();
	const bool bSellingToShop = TargetInventory->IsShopInventory();
	const bool bInfiniteShopPurchase = bBuyingFromShop && SourceInventory->DoesShopHaveInfiniteStock();

	if (bBuyingFromShop && bSellingToShop)
	{
		if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::InvalidShop;
		return false;
	}

	// P1-08: 商店购买预检剩余可买量与单价，拒绝钱不够买 1 个时的误判成功
	int32 RemainingToTransfer = SourceItem->GetTotalStackCount();
	if (bBuyingFromShop)
	{
		ENI_InventoryTransactionFailureReason ShopFail = ENI_InventoryTransactionFailureReason::None;
		int32 UnitPrice = 0;
		if (!TargetInventory->CanBuyerPurchaseFromShopSlot(SourceInventory, SourceSlotIndex, 1, ShopFail, UnitPrice))
		{
			if (OutFailureReason) *OutFailureReason = ShopFail;
			return false;
		}
		if (UnitPrice > 0)
		{
			const int32 MaxAffordable = TargetInventory->GetMoney() / UnitPrice;
			if (MaxAffordable <= 0)
			{
				if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::InsufficientFunds;
				return false;
			}
			RemainingToTransfer = FMath::Min(RemainingToTransfer, MaxAffordable);
		}
	}
	else if (bSellingToShop)
	{
		// 出售整堆给商店，单次事务即可（含非空便携袋、不可售、商店余额校验）
		FNI_InventoryTransactionRequest SellReq;
		SellReq.SourceInventory = SourceInventory;
		SellReq.SourceSlotIndex = SourceSlotIndex;
		SellReq.TargetInventory = TargetInventory;
		SellReq.TargetSlotIndex = INDEX_NONE;
		SellReq.StackCount = RemainingToTransfer;
		const FNI_InventoryTransactionResult SellRes = TryExecuteInventoryTransactionInternal(SellReq, false);
		if (OutTransferredCount) *OutTransferredCount = SellRes.ChangedStackCount;
		if (OutFailureReason) *OutFailureReason = SellRes.FailureReason;
		return SellRes.bSuccess && SellRes.ChangedStackCount > 0;
	}

	FScopedRevisionBatcher SourceBatcher(SourceInventory);
	FScopedRevisionBatcher TargetBatcher(TargetInventory);

	int32 TotalTransferred = 0;
	ENI_InventoryTransactionFailureReason LastFailure = ENI_InventoryTransactionFailureReason::NoRoom;
	const FNI_ItemManifest SourceManifest = SourceItem->GetItemManifest();
	const int32 TargetSlotCount = TargetInventory->GetInventorySlotCount();

	auto IsTerminalShopFailure = [](ENI_InventoryTransactionFailureReason Reason) -> bool
	{
		return Reason == ENI_InventoryTransactionFailureReason::InsufficientFunds ||
			Reason == ENI_InventoryTransactionFailureReason::ShopDoesNotSell ||
			Reason == ENI_InventoryTransactionFailureReason::ShopDoesNotBuy ||
			Reason == ENI_InventoryTransactionFailureReason::MerchantInsufficientFunds ||
			Reason == ENI_InventoryTransactionFailureReason::NonSellable ||
			Reason == ENI_InventoryTransactionFailureReason::NoBuyPrice ||
			Reason == ENI_InventoryTransactionFailureReason::NoSellPrice ||
			Reason == ENI_InventoryTransactionFailureReason::InteractionRequired ||
			Reason == ENI_InventoryTransactionFailureReason::PermissionDenied;
	};

	// Phase 1: 优先合堆到目标容器中已有的兼容堆叠槽位
	if (SourceItem->IsStackable() && !RequiresSingleInstanceStack(SourceManifest))
	{
		for (int32 TargetSlot = 0; TargetSlot < TargetSlotCount && RemainingToTransfer > 0; ++TargetSlot)
		{
			UNI_InventoryItem* CurrentSource = SourceInventory->GetItemAtSlot(SourceSlotIndex);
			if (!IsValid(CurrentSource)) break;

			UNI_InventoryItem* TargetSlotItem = TargetInventory->GetItemAtSlot(TargetSlot);
			if (!IsValid(TargetSlotItem) || !TargetSlotItem->IsStackable()) continue;
			if (RequiresSingleInstanceStack(TargetSlotItem->GetItemManifest())) continue;
			if (!TargetSlotItem->GetItemManifest().IsStackCompatibleWith(CurrentSource->GetItemManifest())) continue;

			const int32 Room = FMath::Max(0, TargetSlotItem->GetMaxStackSize() - TargetSlotItem->GetTotalStackCount());
			if (Room <= 0) continue;

			FNI_InventoryTransactionRequest MergeReq;
			MergeReq.SourceInventory = SourceInventory;
			MergeReq.SourceSlotIndex = SourceSlotIndex;
			MergeReq.TargetInventory = TargetInventory;
			MergeReq.TargetSlotIndex = TargetSlot;
			MergeReq.StackCount = FMath::Min(RemainingToTransfer, Room);

			const FNI_InventoryTransactionResult MergeRes = TryExecuteInventoryTransactionInternal(MergeReq, false);
			if (MergeRes.bSuccess && MergeRes.ChangedStackCount > 0)
			{
				TotalTransferred += MergeRes.ChangedStackCount;
				RemainingToTransfer -= MergeRes.ChangedStackCount;
			}
			else
			{
				LastFailure = MergeRes.FailureReason;
				if (IsTerminalShopFailure(MergeRes.FailureReason))
				{
					RemainingToTransfer = 0;
					break;
				}
			}
		}
	}

	// Phase 2: 放入空槽位（带显式进展守卫防止死循环，P1-08）
	while (RemainingToTransfer > 0)
	{
		UNI_InventoryItem* CurrentSource = SourceInventory->GetItemAtSlot(SourceSlotIndex);
		if (!IsValid(CurrentSource)) break;

		const int32 EmptySlot = TargetInventory->FindFirstEmptySlotForManifest(CurrentSource->GetItemManifest());
		if (EmptySlot == INDEX_NONE)
		{
			LastFailure = ENI_InventoryTransactionFailureReason::NoRoom;
			break;
		}

		const int32 MaxStack = FMath::Max(1, CurrentSource->GetMaxStackSize());
		FNI_InventoryTransactionRequest PlaceReq;
		PlaceReq.SourceInventory = SourceInventory;
		PlaceReq.SourceSlotIndex = SourceSlotIndex;
		PlaceReq.TargetInventory = TargetInventory;
		PlaceReq.TargetSlotIndex = EmptySlot;
		PlaceReq.StackCount = FMath::Min(RemainingToTransfer, MaxStack);

		const FNI_InventoryTransactionResult PlaceRes = TryExecuteInventoryTransactionInternal(PlaceReq, false);
		if (!PlaceRes.bSuccess || PlaceRes.ChangedStackCount <= 0)
		{
			LastFailure = PlaceRes.FailureReason;
			break;
		}

		TotalTransferred += PlaceRes.ChangedStackCount;
		RemainingToTransfer -= PlaceRes.ChangedStackCount;

		if (bInfiniteShopPurchase && RemainingToTransfer <= 0) break;
	}

	if (TotalTransferred > 0)
	{
		SourceBatcher.Commit();
		TargetBatcher.Commit();
		if (OutTransferredCount) *OutTransferredCount = TotalTransferred;
		if (OutFailureReason) *OutFailureReason = ENI_InventoryTransactionFailureReason::None;
		return true;
	}

	SourceBatcher.DiscardRevisionIncrement();
	TargetBatcher.DiscardRevisionIncrement();
	if (OutFailureReason) *OutFailureReason = LastFailure;
	return false;
}
