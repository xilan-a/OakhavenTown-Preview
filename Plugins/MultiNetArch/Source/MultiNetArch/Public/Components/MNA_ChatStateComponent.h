// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Types/MNA_ChatTypes.h"
#include "MNA_ChatStateComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnChatMessageReceivedSignature, const FMNA_ChatMessageItem&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMNA_OnChatHistoryClearedSignature);

/**
 * Replicated component mounted on AGameStateBase that manages the FFastArraySerializer chat ring buffer,
 * server-side profanity filtering, and client-side mute/block filtering.
 */
UCLASS(ClassGroup = (MultiNetArch), meta = (BlueprintSpawnableComponent))
class MULTINETARCH_API UMNA_ChatStateComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMNA_ChatStateComponent();

	UFUNCTION(BlueprintPure, Category = "MNA|Chat", meta = (WorldContext = "WorldContextObject"))
	static UMNA_ChatStateComponent* Get(const UObject* WorldContextObject);

	/** Returns true if a player is permitted to send messages to the specified channel tag (empty, Global, or Party) */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat")
	static bool IsPlayerSendableChannelTag(UPARAM(meta = (Categories = "MNA.Chat.Channel")) const FGameplayTag& ChannelTag);

	/** Broadcast a player or channel chat message on server authority */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Chat")
	void BroadcastChatMessage_Authority(
		const FString& SenderStableId,
		const FString& SenderNickname,
		const FString& MessageContent,
		EMNA_ChatMessageType MessageType = EMNA_ChatMessageType::Player,
		UPARAM(meta = (Categories = "MNA.Chat.Channel")) FGameplayTag ChannelTag = FGameplayTag(),
		bool bAlreadyModerated = false);

	/** Broadcast a system or announcement message on server authority */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Chat")
	void SendSystemAnnouncement_Authority(
		const FString& AnnouncementText,
		bool bIsMajorAnnouncement = false);

	/** Push a local-only or private message (such as Whisper or CommandFeedback) into local UI listeners */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat")
	void PushLocalChatMessage(const FMNA_ChatMessageItem& LocalMessage);

	/** Clear local chat widget history (e.g. via /clear command) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat")
	void RequestClearLocalChatHistory();

	/** Retrieve all cached messages in chronological order (excluding locally muted senders) */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat")
	TArray<FMNA_ChatMessageItem> GetChatHistory() const;

	// --- Profanity Filter & Sanitization ---

	/** Delegate sensitive-word masking to UMNA_ChatModerationLibrary when bEnableProfanityFilter is active */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat")
	static FString FilterProfanity(const FString& RawMessage);

	/** Sanitize raw message length/control chars and mask configured/built-in profanity words */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat")
	static FString SanitizeAndFilterChatMessage(const FString& RawMessage);

	// --- Local Mute / Block List ---

	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|Mute")
	void MutePlayerByStableId(const FString& TargetStableId, const FString& OptionalKnownNickname = TEXT(""));

	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|Mute")
	void UnmutePlayerByStableId(const FString& TargetStableId);

	UFUNCTION(BlueprintPure, Category = "MNA|Chat|Mute")
	FString FindMutedStableIdByNicknameOrId(const FString& NameOrIdToken) const;

	UFUNCTION(BlueprintPure, Category = "MNA|Chat|Mute")
	bool IsPlayerMuted(const FString& TargetStableId) const;

	UFUNCTION(BlueprintPure, Category = "MNA|Chat|Mute")
	TArray<FString> GetMutedPlayerStableIds() const { return LocalMutedStableIds.Array(); }

	/** Persist LocalMutedStableIds to UMNA_ClientProfileSaveGame on disk */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|Mute")
	bool SaveMuteListToClientProfile() const;

	/** Load persisted mute list from UMNA_ClientProfileSaveGame on disk */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|Mute")
	bool LoadMuteListFromClientProfile();

	/** Internal callback invoked by FMNA_ChatMessageArray when a new item arrives */
	void HandleReplicatedChatMessage(const FMNA_ChatMessageItem& Message);

	UPROPERTY(BlueprintAssignable, Category = "MNA|Chat")
	FMNA_OnChatMessageReceivedSignature OnChatMessageReceived;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Chat")
	FMNA_OnChatHistoryClearedSignature OnChatHistoryCleared;

protected:
	virtual void OnRegister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(Replicated)
	FMNA_ChatMessageArray ChatMessages;

private:
	struct FMNA_LocalChatHistoryEntry
	{
		FMNA_ChatMessageItem Message;
		int64 AnchorReplicatedSequenceId = 0;
		uint64 LocalInsertionOrder = 0;
	};

	static FString SanitizeChatMessageBasic(const FString& RawMessage);
	void RequestThrottledForceNetUpdate();
	void ExecuteDeferredForceNetUpdate();

	TSet<FString> LocalMutedStableIds;
	TMap<FString, FString> LocalMutedNicknames;
	TArray<FMNA_LocalChatHistoryEntry> LocalChatHistory;
	uint64 NextLocalChatInsertionOrder = 1;
	int64 LocalClearedSequenceWatermark = 0;
	double LastForceNetUpdateRealTime = -1.0;
	FTimerHandle DeferredForceNetUpdateTimerHandle;
};
