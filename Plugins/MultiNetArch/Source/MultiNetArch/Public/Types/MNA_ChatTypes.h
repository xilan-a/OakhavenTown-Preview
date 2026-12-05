// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "MNA_ChatTypes.generated.h"

class UMNA_ChatStateComponent;

/**
 * Semantic category of a chat message.
 */
UENUM(BlueprintType)
enum class EMNA_ChatMessageType : uint8
{
	Player          UMETA(DisplayName = "玩家消息"),
	System          UMETA(DisplayName = "系统提示"),
	Announcement    UMETA(DisplayName = "全服公告"),
	Whisper         UMETA(DisplayName = "私聊密语"),
	Party           UMETA(DisplayName = "队伍/房间"),
	CommandFeedback UMETA(DisplayName = "指令回显")
};

/**
 * Single replicated chat message item inside FMNA_ChatMessageArray.
 * Uses a monotonically increasing SequenceId so ring-buffer slot replacement preserves exact chronological order
 * without shifting array indices via RemoveAt(0).
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_ChatMessageItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	/** Monotonic sequence number assigned by authority (>0 for valid messages) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat")
	int64 SequenceId = 0;

	/** Channel tag (e.g. MNA.Chat.Channel.Global, Party, Whisper, System, Announcement) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat", meta = (Categories = "MNA.Chat.Channel"))
	FGameplayTag ChannelTag;

	/** Sender's persistent StablePlayerId (empty for system announcements) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat")
	FString SenderStableId;

	/** Sender's display nickname */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat")
	FString SenderNickname;

	/** Optional target recipient StablePlayerId (for Whisper messages) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat")
	FString RecipientStableId;

	/** Sanitized message body */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat")
	FString MessageContent;

	/** UTC timestamp when the message was created */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat")
	FDateTime Timestamp = FDateTime(0);

	/** Semantic message type */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat")
	EMNA_ChatMessageType MessageType = EMNA_ChatMessageType::Player;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FMNA_OnNativeChatMessageAdded, const FMNA_ChatMessageItem&);

/**
 * Fixed-capacity FFastArraySerializer ring buffer for public/channel chat messages.
 *
 * Guarantees:
 * 1. Single broadcast per SequenceId (only array-level PostReplicatedAdd/PostReplicatedChange dispatches events,
 *    guarded by LastDispatchedSequenceId).
 * 2. Zero index shifting on overflow by overwriting the slot with the lowest SequenceId when capacity is reached.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_ChatMessageArray : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FMNA_ChatMessageItem> Items;

	/** Non-replicated back-pointer to the owning UMNA_ChatStateComponent */
	UPROPERTY(Transient, NotReplicated)
	TObjectPtr<UMNA_ChatStateComponent> OwningChatComponent = nullptr;

	/** Non-replicated delegate for direct C++ / test listeners */
	FMNA_OnNativeChatMessageAdded OnNativeMessageAdded;

	/** Tracks the highest SequenceId already dispatched on this instance to guarantee single broadcast */
	int64 LastDispatchedSequenceId = 0;

	/** Monotonic counter used when appending items */
	int64 NextSequenceId = 1;

	// ~FFastArraySerializer interface
	void PostReplicatedAdd(const TArrayView<int32> AddedIndices, int32 FinalSize);
	void PostReplicatedChange(const TArrayView<int32> ChangedIndices, int32 FinalSize);
	void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters);

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms);

	/** Append or ring-replace a message on server authority and return the assigned item */
	const FMNA_ChatMessageItem& AddMessage_Authority(
		const FString& InSenderId,
		const FString& InSenderNickname,
		const FString& InContent,
		EMNA_ChatMessageType InType,
		FGameplayTag InChannelTag,
		int32 MaxCapacity = 100);

	/** Return all items sorted chronologically by SequenceId */
	void GetChronologicalMessages(TArray<FMNA_ChatMessageItem>& OutMessages) const;

private:
	void BufferReplicatedIndices(const TArrayView<int32>& Indices, TArray<FMNA_ChatMessageItem>& OutItems) const;
	void DispatchReplicatedIndices(const TArrayView<int32>& Indices);
	void DispatchCopiedItems(TArray<FMNA_ChatMessageItem>& InOutItems);

	/** Transient batching state used during NetDeltaSerialize so Add+Change callbacks merge before SequenceId-sorted dispatch */
	bool bInNetDeltaReceive = false;
	TArray<FMNA_ChatMessageItem> PendingReplicatedItems;

	/** Safe fallback storage so AddMessage_Authority never returns a dangling reference under reentrant callbacks */
	FMNA_ChatMessageItem LastAddedMessageFallback;
};

template<>
struct TStructOpsTypeTraits<FMNA_ChatMessageArray> : public TStructOpsTypeTraitsBase2<FMNA_ChatMessageArray>
{
	enum
	{
		WithNetDeltaSerializer = true,
	};
};
