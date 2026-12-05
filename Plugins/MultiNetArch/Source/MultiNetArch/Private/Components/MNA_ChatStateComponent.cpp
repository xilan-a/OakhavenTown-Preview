// Copyright Cooker Team. All Rights Reserved.

#include "Components/MNA_ChatStateComponent.h"
#include "MultiNetArch.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#include "Types/MNA_Tags.h"
#include "SaveGame/MNA_SaveGame.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Algo/Sort.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace MNA_ChatStateInternal
{
	static constexpr double ForceNetUpdateMinIntervalSeconds = 0.05;
}

UMNA_ChatStateComponent::UMNA_ChatStateComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	ChatMessages.OwningChatComponent = this;
}

UMNA_ChatStateComponent* UMNA_ChatStateComponent::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (const AGameStateBase* DirectGS = Cast<AGameStateBase>(WorldContextObject)) return DirectGS->FindComponentByClass<UMNA_ChatStateComponent>();
	const UWorld* World = WorldContextObject->GetWorld();
	if (!World || !World->GetGameState()) return nullptr;
	return World->GetGameState()->FindComponentByClass<UMNA_ChatStateComponent>();
}

bool UMNA_ChatStateComponent::IsPlayerSendableChannelTag(const FGameplayTag& ChannelTag)
{
	if (!ChannelTag.IsValid()) return true;
	return ChannelTag == MNA_Tags::Chat_Channel_Global || ChannelTag == MNA_Tags::Chat_Channel_Party;
}

void UMNA_ChatStateComponent::OnRegister()
{
	Super::OnRegister();
	ChatMessages.OwningChatComponent = this;
}

void UMNA_ChatStateComponent::BeginPlay()
{
	Super::BeginPlay();
	ChatMessages.OwningChatComponent = this;

	const UWorld* World = GetWorld();
	if (!IsRunningDedicatedServer())
	{
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		if (GameInstance && GameInstance->GetNumLocalPlayers() > 0)
		{
			LoadMuteListFromClientProfile();
		}
	}

	if (World && World->IsGameWorld() && UMNA_DeveloperSettings::GetActiveConfig().bEnableProfanityFilter)
	{
		UMNA_ChatModerationLibrary::PrewarmSensitiveLexiconAsync();
	}
}

void UMNA_ChatStateComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeferredForceNetUpdateTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void UMNA_ChatStateComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMNA_ChatStateComponent, ChatMessages);
}

void UMNA_ChatStateComponent::RequestThrottledForceNetUpdate()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	UWorld* World = GetWorld();
	const double NowReal = FPlatformTime::Seconds();
	const bool bWorldPaused = World && World->IsPaused();
	if (bWorldPaused ||
		LastForceNetUpdateRealTime < 0.0 ||
		(NowReal - LastForceNetUpdateRealTime) >= MNA_ChatStateInternal::ForceNetUpdateMinIntervalSeconds)
	{
		LastForceNetUpdateRealTime = NowReal;
		if (World) World->GetTimerManager().ClearTimer(DeferredForceNetUpdateTimerHandle);
		OwnerActor->ForceNetUpdate();
		return;
	}

	if (World && !World->GetTimerManager().IsTimerActive(DeferredForceNetUpdateTimerHandle))
	{
		const float DelaySeconds = static_cast<float>(FMath::Max(
			0.01,
			MNA_ChatStateInternal::ForceNetUpdateMinIntervalSeconds - (NowReal - LastForceNetUpdateRealTime)));
		TWeakObjectPtr<UMNA_ChatStateComponent> WeakThis(this);
		World->GetTimerManager().SetTimer(
			DeferredForceNetUpdateTimerHandle,
			FTimerDelegate::CreateLambda([WeakThis]()
			{
				if (UMNA_ChatStateComponent* StrongThis = WeakThis.Get()) StrongThis->ExecuteDeferredForceNetUpdate();
			}),
			DelaySeconds,
			false);
	}
}

void UMNA_ChatStateComponent::ExecuteDeferredForceNetUpdate()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	LastForceNetUpdateRealTime = FPlatformTime::Seconds();
	OwnerActor->ForceNetUpdate();
}

void UMNA_ChatStateComponent::BroadcastChatMessage_Authority(
	const FString& SenderStableId,
	const FString& SenderNickname,
	const FString& MessageContent,
	EMNA_ChatMessageType MessageType,
	FGameplayTag ChannelTag,
	bool bAlreadyModerated)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const bool bIsSystemOrAnnouncement = (MessageType == EMNA_ChatMessageType::System || MessageType == EMNA_ChatMessageType::Announcement);
	if (!Config.bEnableChatSystem && !bIsSystemOrAnnouncement) return;

	FString SanitizedContent;
	if (bIsSystemOrAnnouncement)
	{
		SanitizedContent = UMNA_ChatModerationLibrary::StripUnsafeInvisibleChars(MessageContent).TrimStartAndEnd();
	}
	else if (bAlreadyModerated)
	{
		SanitizedContent = SanitizeChatMessageBasic(MessageContent);
	}
	else
	{
		SanitizedContent = SanitizeAndFilterChatMessage(MessageContent);
	}
	if (SanitizedContent.IsEmpty()) return;

	const FString EffectiveNickname = (Config.bApplyModerationToNicknames && !bIsSystemOrAnnouncement)
		? UMNA_ChatModerationLibrary::SanitizeNicknameForDisplay(SenderNickname)
		: UMNA_ChatModerationLibrary::StripUnsafeInvisibleChars(SenderNickname).TrimStartAndEnd();

	const int32 MaxCap = FMath::Clamp(Config.MaxChatHistoryCapacity, 10, 500);
	FGameplayTag EffectiveChannel;
	if (bIsSystemOrAnnouncement)
	{
		EffectiveChannel = ChannelTag.IsValid()
			? ChannelTag
			: (MessageType == EMNA_ChatMessageType::Announcement ? MNA_Tags::Chat_Channel_Announcement : MNA_Tags::Chat_Channel_System);
	}
	else
	{
		if (ChannelTag.IsValid())
		{
			if (IsPlayerSendableChannelTag(ChannelTag))
			{
				EffectiveChannel = ChannelTag;
			}
			else
			{
				UE_LOG(LogMNA, Warning,
					TEXT("[MNA Chat] Non-player channel tag '%s' rejected for player message from '%s'; falling back to safe player channel."),
					*ChannelTag.ToString(),
					*SenderStableId);
				EffectiveChannel = (MessageType == EMNA_ChatMessageType::Party)
					? MNA_Tags::Chat_Channel_Party
					: MNA_Tags::Chat_Channel_Global;
			}
		}
		else
		{
			const bool bDefaultIsSendable = Config.DefaultChatChannelTag.IsValid() && IsPlayerSendableChannelTag(Config.DefaultChatChannelTag);
			EffectiveChannel = bDefaultIsSendable
				? Config.DefaultChatChannelTag
				: ((MessageType == EMNA_ChatMessageType::Party) ? MNA_Tags::Chat_Channel_Party : MNA_Tags::Chat_Channel_Global);
		}
	}

	ChatMessages.OwningChatComponent = this;
	ChatMessages.AddMessage_Authority(
		SenderStableId,
		EffectiveNickname.IsEmpty() ? SenderNickname : EffectiveNickname,
		SanitizedContent,
		MessageType,
		EffectiveChannel,
		MaxCap);
	RequestThrottledForceNetUpdate();
}

void UMNA_ChatStateComponent::SendSystemAnnouncement_Authority(const FString& AnnouncementText, bool bIsMajorAnnouncement)
{
	BroadcastChatMessage_Authority(
		TEXT("SYSTEM"),
		bIsMajorAnnouncement ? TEXT("全服公告") : TEXT("系统"),
		AnnouncementText,
		bIsMajorAnnouncement ? EMNA_ChatMessageType::Announcement : EMNA_ChatMessageType::System,
		bIsMajorAnnouncement ? MNA_Tags::Chat_Channel_Announcement : MNA_Tags::Chat_Channel_System,
		true);
}

void UMNA_ChatStateComponent::PushLocalChatMessage(const FMNA_ChatMessageItem& LocalMessage)
{
	if (IsPlayerMuted(LocalMessage.SenderStableId)) return;

	FMNA_ChatMessageItem StoredMessage = LocalMessage;
	if (StoredMessage.Timestamp.GetTicks() == 0)
	{
		StoredMessage.Timestamp = FDateTime::UtcNow();
	}

	int64 AnchorSeq = ChatMessages.LastDispatchedSequenceId;
	for (const FMNA_ChatMessageItem& Item : ChatMessages.Items)
	{
		AnchorSeq = FMath::Max(AnchorSeq, Item.SequenceId);
	}

	FMNA_LocalChatHistoryEntry Entry;
	Entry.Message = StoredMessage;
	Entry.AnchorReplicatedSequenceId = AnchorSeq;
	Entry.LocalInsertionOrder = NextLocalChatInsertionOrder++;
	LocalChatHistory.Add(MoveTemp(Entry));

	const int32 MaxLocalCap = FMath::Clamp(UMNA_DeveloperSettings::GetActiveConfig().MaxChatHistoryCapacity, 10, 500);
	if (LocalChatHistory.Num() > MaxLocalCap)
	{
		LocalChatHistory.RemoveAt(0, LocalChatHistory.Num() - MaxLocalCap);
	}

	OnChatMessageReceived.Broadcast(StoredMessage);
}

void UMNA_ChatStateComponent::RequestClearLocalChatHistory()
{
	int64 HighestSeq = ChatMessages.LastDispatchedSequenceId;
	for (const FMNA_ChatMessageItem& Item : ChatMessages.Items)
	{
		HighestSeq = FMath::Max(HighestSeq, Item.SequenceId);
	}
	LocalClearedSequenceWatermark = HighestSeq;
	LocalChatHistory.Reset();
	OnChatHistoryCleared.Broadcast();
}

TArray<FMNA_ChatMessageItem> UMNA_ChatStateComponent::GetChatHistory() const
{
	TArray<FMNA_ChatMessageItem> Chronological;
	ChatMessages.GetChronologicalMessages(Chronological);

	if (LocalMutedStableIds.Num() == 0 && LocalClearedSequenceWatermark <= 0 && LocalChatHistory.Num() == 0) return Chronological;

	struct FMergedHistoryEntry
	{
		FMNA_ChatMessageItem Item;
		int64 SortSequenceId = 0;
		uint64 LocalOrder = 0;
	};

	TArray<FMergedHistoryEntry> Merged;
	Merged.Reserve(Chronological.Num() + LocalChatHistory.Num());

	for (const FMNA_ChatMessageItem& Item : Chronological)
	{
		if (LocalClearedSequenceWatermark > 0 && Item.SequenceId > 0 && Item.SequenceId <= LocalClearedSequenceWatermark) continue;
		if (IsPlayerMuted(Item.SenderStableId)) continue;
		Merged.Add({ Item, Item.SequenceId, 0 });
	}

	for (const FMNA_LocalChatHistoryEntry& LocalEntry : LocalChatHistory)
	{
		if (IsPlayerMuted(LocalEntry.Message.SenderStableId)) continue;
		Merged.Add({ LocalEntry.Message, LocalEntry.AnchorReplicatedSequenceId, LocalEntry.LocalInsertionOrder });
	}

	Algo::Sort(Merged, [](const FMergedHistoryEntry& A, const FMergedHistoryEntry& B)
	{
		if (A.SortSequenceId != B.SortSequenceId) return A.SortSequenceId < B.SortSequenceId;
		return A.LocalOrder < B.LocalOrder;
	});

	TArray<FMNA_ChatMessageItem> Filtered;
	Filtered.Reserve(Merged.Num());
	for (FMergedHistoryEntry& Entry : Merged)
	{
		Filtered.Add(MoveTemp(Entry.Item));
	}
	return Filtered;
}

FString UMNA_ChatStateComponent::FilterProfanity(const FString& RawMessage)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableProfanityFilter) return RawMessage;
	int32 HitCount = 0;
	return UMNA_ChatModerationLibrary::MaskSensitiveWords(RawMessage, HitCount);
}

FString UMNA_ChatStateComponent::SanitizeChatMessageBasic(const FString& RawMessage)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const int32 MaxLines = FMath::Max(1, Config.MaxChatMessageLines);

	// Unconditionally strip BiDi reversal controls, malformed surrogates, and isolated zero-width chars
	const FString SafeBase = UMNA_ChatModerationLibrary::StripUnsafeInvisibleChars(RawMessage);

	FString Cleaned;
	Cleaned.Reserve(SafeBase.Len());
	int32 CurrentLines = 1;
	for (int32 i = 0; i < SafeBase.Len(); ++i)
	{
		const TCHAR Ch = SafeBase[i];
		if (Ch == TEXT('\r'))
		{
			if (i + 1 < SafeBase.Len() && SafeBase[i + 1] == TEXT('\n')) continue;
			if (CurrentLines < MaxLines)
			{
				Cleaned.AppendChar(TEXT('\n'));
				++CurrentLines;
			}
			else
			{
				Cleaned.AppendChar(TEXT(' '));
			}
			continue;
		}
		if (Ch == TEXT('\n'))
		{
			if (CurrentLines < MaxLines)
			{
				Cleaned.AppendChar(TEXT('\n'));
				++CurrentLines;
			}
			else
			{
				Cleaned.AppendChar(TEXT(' '));
			}
			continue;
		}
		if (Ch == TEXT('\t'))
		{
			Cleaned.AppendChar(TEXT(' '));
			continue;
		}
		if (FChar::IsControl(Ch)) continue;
		Cleaned.AppendChar(Ch);
	}
	Cleaned.TrimStartAndEndInline();
	if (Cleaned.IsEmpty()) return FString();

	const int32 MaxLen = FMath::Max(16, Config.MaxChatMessageLength);
	if (Cleaned.Len() > MaxLen)
	{
		Cleaned = UMNA_ChatModerationLibrary::TruncateUtf16Safe(Cleaned, MaxLen);
	}

	return Cleaned;
}

FString UMNA_ChatStateComponent::SanitizeAndFilterChatMessage(const FString& RawMessage)
{
	FString Cleaned = SanitizeChatMessageBasic(RawMessage);
	if (Cleaned.IsEmpty()) return FString();

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (Config.bEnableProfanityFilter)
	{
		Cleaned = FilterProfanity(Cleaned);
		const int32 MaxLen = FMath::Max(16, Config.MaxChatMessageLength);
		if (Cleaned.Len() > MaxLen)
		{
			Cleaned = UMNA_ChatModerationLibrary::TruncateUtf16Safe(Cleaned, MaxLen);
		}
	}

	return Cleaned;
}

void UMNA_ChatStateComponent::MutePlayerByStableId(const FString& TargetStableId, const FString& OptionalKnownNickname)
{
	const FString Trimmed = TargetStableId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return;

	LocalMutedStableIds.Add(Trimmed);
	const FString TrimmedNick = OptionalKnownNickname.TrimStartAndEnd();
	if (!TrimmedNick.IsEmpty())
	{
		LocalMutedNicknames.Add(Trimmed, TrimmedNick);
	}
}

void UMNA_ChatStateComponent::UnmutePlayerByStableId(const FString& TargetStableId)
{
	const FString Trimmed = TargetStableId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return;

	LocalMutedStableIds.Remove(Trimmed);
	LocalMutedNicknames.Remove(Trimmed);
}

FString UMNA_ChatStateComponent::FindMutedStableIdByNicknameOrId(const FString& NameOrIdToken) const
{
	const FString Trimmed = NameOrIdToken.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return FString();

	for (const FString& MutedId : LocalMutedStableIds)
	{
		if (MutedId.Equals(Trimmed, ESearchCase::IgnoreCase)) return MutedId;
	}
	for (const TPair<FString, FString>& Pair : LocalMutedNicknames)
	{
		if (Pair.Value.Equals(Trimmed, ESearchCase::IgnoreCase) && LocalMutedStableIds.Contains(Pair.Key)) return Pair.Key;
	}
	return FString();
}

bool UMNA_ChatStateComponent::IsPlayerMuted(const FString& TargetStableId) const
{
	const FString Trimmed = TargetStableId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;
	return LocalMutedStableIds.Contains(Trimmed);
}

bool UMNA_ChatStateComponent::SaveMuteListToClientProfile() const
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableClientProfilePersistence) return false;
	UMNA_ClientProfileSaveGame* ProfileSave = UMNA_ClientProfileSaveGame::LoadOrCreateClientProfile(this);
	if (!ProfileSave) return false;

	ProfileSave->MutedPlayerStableIds = LocalMutedStableIds.Array();
	ProfileSave->SavedMutedNicknames = LocalMutedNicknames;
	ProfileSave->MutedPlayerNicknames = LocalMutedNicknames;
	return UMNA_ClientProfileSaveGame::SaveClientProfile(this, ProfileSave);
}

bool UMNA_ChatStateComponent::LoadMuteListFromClientProfile()
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableClientProfilePersistence) return false;
	UMNA_ClientProfileSaveGame* ProfileSave = UMNA_ClientProfileSaveGame::LoadOrCreateClientProfile(this);
	if (!ProfileSave) return false;

	LocalMutedStableIds.Reset();
	LocalMutedNicknames.Reset();

	for (const FString& MutedId : ProfileSave->MutedPlayerStableIds)
	{
		const FString Trimmed = MutedId.TrimStartAndEnd();
		if (!Trimmed.IsEmpty())
		{
			LocalMutedStableIds.Add(Trimmed);
		}
	}

	auto MergeNicknames = [this](const TMap<FString, FString>& SourceMap)
	{
		for (const TPair<FString, FString>& Pair : SourceMap)
		{
			const FString TrimmedId = Pair.Key.TrimStartAndEnd();
			const FString TrimmedNick = Pair.Value.TrimStartAndEnd();
			if (!TrimmedId.IsEmpty() && !TrimmedNick.IsEmpty() && LocalMutedStableIds.Contains(TrimmedId))
			{
				LocalMutedNicknames.Add(TrimmedId, TrimmedNick);
			}
		}
	};

	// Load legacy MutedPlayerNicknames first, then overlay SavedMutedNicknames as authoritative
	MergeNicknames(ProfileSave->MutedPlayerNicknames);
	MergeNicknames(ProfileSave->SavedMutedNicknames);
	return true;
}

void UMNA_ChatStateComponent::HandleReplicatedChatMessage(const FMNA_ChatMessageItem& Message)
{
	if (IsPlayerMuted(Message.SenderStableId)) return;
	OnChatMessageReceived.Broadcast(Message);
}
