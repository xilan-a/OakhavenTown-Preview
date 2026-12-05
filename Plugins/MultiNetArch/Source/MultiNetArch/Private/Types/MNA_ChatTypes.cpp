// Copyright Cooker Team. All Rights Reserved.

#include "Types/MNA_ChatTypes.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Types/MNA_Tags.h"
#include "Algo/Sort.h"

bool FMNA_ChatMessageArray::NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
{
	const bool bReceiving = (DeltaParms.Reader != nullptr) || DeltaParms.bUpdateUnmappedObjects;
	if (!bReceiving)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FMNA_ChatMessageItem, FMNA_ChatMessageArray>(Items, DeltaParms, *this);
	}

	const bool bPrevReceiving = bInNetDeltaReceive;
	bInNetDeltaReceive = true;
	PendingReplicatedItems.Reset();

	const bool bResult = FFastArraySerializer::FastArrayDeltaSerialize<FMNA_ChatMessageItem, FMNA_ChatMessageArray>(Items, DeltaParms, *this);

	bInNetDeltaReceive = bPrevReceiving;
	if (!bResult) PendingReplicatedItems.Reset();
	return bResult;
}

void FMNA_ChatMessageArray::PostReplicatedAdd(const TArrayView<int32> AddedIndices, int32 FinalSize)
{
	if (bInNetDeltaReceive)
	{
		BufferReplicatedIndices(AddedIndices, PendingReplicatedItems);
		return;
	}
	DispatchReplicatedIndices(AddedIndices);
}

void FMNA_ChatMessageArray::PostReplicatedChange(const TArrayView<int32> ChangedIndices, int32 FinalSize)
{
	if (bInNetDeltaReceive)
	{
		BufferReplicatedIndices(ChangedIndices, PendingReplicatedItems);
		return;
	}
	DispatchReplicatedIndices(ChangedIndices);
}

void FMNA_ChatMessageArray::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters)
{
	TArray<FMNA_ChatMessageItem> BatchToDispatch = MoveTemp(PendingReplicatedItems);
	PendingReplicatedItems.Reset();

	// Fallback for direct PostReplicatedReceive calls (e.g. unit tests) that did not buffer via NetDeltaSerialize
	if (BatchToDispatch.Num() == 0 && !bInNetDeltaReceive)
	{
		BatchToDispatch.Reserve(Items.Num());
		for (const FMNA_ChatMessageItem& Item : Items)
		{
			if (Item.SequenceId > LastDispatchedSequenceId)
			{
				BatchToDispatch.Add(Item);
			}
		}
	}

	DispatchCopiedItems(BatchToDispatch);
}

void FMNA_ChatMessageArray::BufferReplicatedIndices(const TArrayView<int32>& Indices, TArray<FMNA_ChatMessageItem>& OutItems) const
{
	if (Indices.Num() == 0) return;

	OutItems.Reserve(OutItems.Num() + Indices.Num());
	for (int32 Index : Indices)
	{
		if (!Items.IsValidIndex(Index)) continue;
		const FMNA_ChatMessageItem& Item = Items[Index];
		if (Item.SequenceId > LastDispatchedSequenceId)
		{
			OutItems.Add(Item);
		}
	}
}

void FMNA_ChatMessageArray::DispatchReplicatedIndices(const TArrayView<int32>& Indices)
{
	if (Indices.Num() == 0) return;

	TArray<FMNA_ChatMessageItem> PendingCopies;
	BufferReplicatedIndices(Indices, PendingCopies);
	DispatchCopiedItems(PendingCopies);
}

void FMNA_ChatMessageArray::DispatchCopiedItems(TArray<FMNA_ChatMessageItem>& InOutItems)
{
	if (InOutItems.Num() == 0) return;

	// Sort strictly by monotonic SequenceId so merged Add/Change ring slots always fire in chronological order
	Algo::Sort(InOutItems, [](const FMNA_ChatMessageItem& A, const FMNA_ChatMessageItem& B)
	{
		return A.SequenceId < B.SequenceId;
	});

	for (const FMNA_ChatMessageItem& ItemCopy : InOutItems)
	{
		if (ItemCopy.SequenceId <= LastDispatchedSequenceId) continue;
		LastDispatchedSequenceId = ItemCopy.SequenceId;
		OnNativeMessageAdded.Broadcast(ItemCopy);
		if (OwningChatComponent)
		{
			OwningChatComponent->HandleReplicatedChatMessage(ItemCopy);
		}
	}
}

const FMNA_ChatMessageItem& FMNA_ChatMessageArray::AddMessage_Authority(
	const FString& InSenderId,
	const FString& InSenderNickname,
	const FString& InContent,
	EMNA_ChatMessageType InType,
	FGameplayTag InChannelTag,
	int32 MaxCapacity)
{
	const int32 SafeCapacity = FMath::Max(1, MaxCapacity);
	const int64 AssignedSeq = NextSequenceId++;
	const FGameplayTag ResolvedChannel = InChannelTag.IsValid() ? InChannelTag : MNA_Tags::Chat_Channel_Global;
	const FDateTime NowUtc = FDateTime::UtcNow();

	// If MaxCapacity was reduced at runtime, trim oldest excess entries first and mark array dirty
	bool bTrimmedArray = false;
	while (Items.Num() > SafeCapacity)
	{
		int32 OldestRemoveIdx = 0;
		int64 OldestRemoveSeq = Items[0].SequenceId;
		for (int32 i = 1; i < Items.Num(); ++i)
		{
			if (Items[i].SequenceId < OldestRemoveSeq)
			{
				OldestRemoveSeq = Items[i].SequenceId;
				OldestRemoveIdx = i;
			}
		}
		Items.RemoveAt(OldestRemoveIdx);
		bTrimmedArray = true;
	}
	if (bTrimmedArray)
	{
		MarkArrayDirty();
	}

	int32 TargetSlot = INDEX_NONE;
	if (Items.Num() < SafeCapacity)
	{
		FMNA_ChatMessageItem NewItem;
		NewItem.SequenceId = AssignedSeq;
		NewItem.ChannelTag = ResolvedChannel;
		NewItem.SenderStableId = InSenderId;
		NewItem.SenderNickname = InSenderNickname;
		NewItem.RecipientStableId.Empty();
		NewItem.MessageContent = InContent;
		NewItem.Timestamp = NowUtc;
		NewItem.MessageType = InType;
		TargetSlot = Items.Add(MoveTemp(NewItem));
	}
	else
	{
		// Ring buffer overwrite: locate the slot with the smallest SequenceId and mutate payload fields in-place
		// WITHOUT invoking FFastArraySerializerItem::operator= (preserving ReplicationID for PostReplicatedChange!)
		int32 OldestIdx = 0;
		int64 OldestSeq = Items[0].SequenceId;
		for (int32 i = 1; i < Items.Num(); ++i)
		{
			if (Items[i].SequenceId < OldestSeq)
			{
				OldestSeq = Items[i].SequenceId;
				OldestIdx = i;
			}
		}

		FMNA_ChatMessageItem& ExistingSlot = Items[OldestIdx];
		ExistingSlot.SequenceId = AssignedSeq;
		ExistingSlot.ChannelTag = ResolvedChannel;
		ExistingSlot.SenderStableId = InSenderId;
		ExistingSlot.SenderNickname = InSenderNickname;
		ExistingSlot.RecipientStableId.Empty();
		ExistingSlot.MessageContent = InContent;
		ExistingSlot.Timestamp = NowUtc;
		ExistingSlot.MessageType = InType;
		TargetSlot = OldestIdx;
	}

	MarkItemDirty(Items[TargetSlot]);
	LastDispatchedSequenceId = FMath::Max(LastDispatchedSequenceId, AssignedSeq);

	// Copy by value before invoking delegates so reentrant callbacks mutating Items never cause UAF
	const FMNA_ChatMessageItem DispatchedCopy = Items[TargetSlot];
	OnNativeMessageAdded.Broadcast(DispatchedCopy);
	if (OwningChatComponent)
	{
		OwningChatComponent->HandleReplicatedChatMessage(DispatchedCopy);
	}

	if (Items.IsValidIndex(TargetSlot) && Items[TargetSlot].SequenceId == AssignedSeq) return Items[TargetSlot];
	for (const FMNA_ChatMessageItem& Candidate : Items)
	{
		if (Candidate.SequenceId == AssignedSeq) return Candidate;
	}
	LastAddedMessageFallback = DispatchedCopy;
	return LastAddedMessageFallback;
}

void FMNA_ChatMessageArray::GetChronologicalMessages(TArray<FMNA_ChatMessageItem>& OutMessages) const
{
	OutMessages = Items;
	Algo::Sort(OutMessages, [](const FMNA_ChatMessageItem& A, const FMNA_ChatMessageItem& B)
	{
		return A.SequenceId < B.SequenceId;
	});
}
