// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Types/SDQ_QuestTypes.h"

namespace SDQ::BlackboardHelper
{
	inline bool HasAuthorityOwner(const UActorComponent* Component)
	{
		return Component && Component->GetOwner() && Component->GetOwner()->HasAuthority();
	}

	inline bool HasFlag(const FGameplayTagContainer& Flags, FGameplayTag FlagTag)
	{
		return FlagTag.IsValid() && Flags.HasTagExact(FlagTag);
	}

	inline void BroadcastFlagDiff(
		const FGameplayTagContainer& CurrentFlags,
		FGameplayTagContainer& LastSyncedFlags,
		FSDQOnNarrativeFlagChanged& OnFlagChanged)
	{
		for (const FGameplayTag& Tag : CurrentFlags)
		{
			if (!LastSyncedFlags.HasTagExact(Tag))
			{
				OnFlagChanged.Broadcast(Tag, true);
			}
		}
		for (const FGameplayTag& OldTag : LastSyncedFlags)
		{
			if (!CurrentFlags.HasTagExact(OldTag))
			{
				OnFlagChanged.Broadcast(OldTag, false);
			}
		}
		LastSyncedFlags = CurrentFlags;
	}

	inline bool SetFlag(
		UActorComponent* Component,
		FGameplayTagContainer& Flags,
		FGameplayTagContainer& LastSyncedFlags,
		FGameplayTag FlagTag,
		bool bValue,
		FSDQOnNarrativeFlagChanged& OnFlagChanged)
	{
		if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativeBlackboard) return false;
		if (!FlagTag.IsValid() || !HasAuthorityOwner(Component)) return false;

		const bool bCurrentlyHas = Flags.HasTagExact(FlagTag);
		if (bCurrentlyHas == bValue) return false;

		if (bValue) Flags.AddTag(FlagTag);
		else Flags.RemoveTag(FlagTag);
		LastSyncedFlags = Flags;

		Component->GetOwner()->ForceNetUpdate();
		OnFlagChanged.Broadcast(FlagTag, bValue);
		return true;
	}

	inline void RestoreFlags(
		UActorComponent* Component,
		FGameplayTagContainer& Flags,
		FGameplayTagContainer& LastSyncedFlags,
		const FGameplayTagContainer& InFlags,
		FSDQOnNarrativeFlagChanged& OnFlagChanged)
	{
		if (!HasAuthorityOwner(Component)) return;
		Flags = InFlags;
		BroadcastFlagDiff(Flags, LastSyncedFlags, OnFlagChanged);
		Component->GetOwner()->ForceNetUpdate();
	}

	inline int32 GetInt(const TArray<FSDQ_NarrativeIntEntry>& Ints, FGameplayTag IntTag)
	{
		if (!IntTag.IsValid()) return 0;
		for (const FSDQ_NarrativeIntEntry& Entry : Ints)
		{
			if (Entry.IntTag == IntTag) return Entry.Value;
		}
		return 0;
	}

	inline void BroadcastIntDiff(
		const TArray<FSDQ_NarrativeIntEntry>& CurrentInts,
		TArray<FSDQ_NarrativeIntEntry>& LastSyncedInts,
		FSDQOnNarrativeIntChanged& OnIntChanged)
	{
		for (const FSDQ_NarrativeIntEntry& NewEntry : CurrentInts)
		{
			const FSDQ_NarrativeIntEntry* OldEntry = LastSyncedInts.FindByPredicate(
				[&NewEntry](const FSDQ_NarrativeIntEntry& E) { return E.IntTag == NewEntry.IntTag; });
			if (!OldEntry || OldEntry->Value != NewEntry.Value)
			{
				OnIntChanged.Broadcast(NewEntry.IntTag, NewEntry.Value);
			}
		}
		for (const FSDQ_NarrativeIntEntry& OldEntry : LastSyncedInts)
		{
			const FSDQ_NarrativeIntEntry* NewEntry = CurrentInts.FindByPredicate(
				[&OldEntry](const FSDQ_NarrativeIntEntry& E) { return E.IntTag == OldEntry.IntTag; });
			if (!NewEntry && OldEntry.Value != 0)
			{
				OnIntChanged.Broadcast(OldEntry.IntTag, 0);
			}
		}
		LastSyncedInts = CurrentInts;
	}

	inline bool SetInt(
		UActorComponent* Component,
		TArray<FSDQ_NarrativeIntEntry>& Ints,
		TArray<FSDQ_NarrativeIntEntry>& LastSyncedInts,
		FGameplayTag IntTag,
		int32 Value,
		FSDQOnNarrativeIntChanged& OnIntChanged)
	{
		if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativeBlackboard) return false;
		if (!IntTag.IsValid() || !HasAuthorityOwner(Component)) return false;

		for (FSDQ_NarrativeIntEntry& Entry : Ints)
		{
			if (Entry.IntTag == IntTag)
			{
				if (Entry.Value == Value) return false;
				Entry.Value = Value;
				LastSyncedInts = Ints;
				Component->GetOwner()->ForceNetUpdate();
				OnIntChanged.Broadcast(IntTag, Value);
				return true;
			}
		}

		Ints.Add(FSDQ_NarrativeIntEntry(IntTag, Value));
		LastSyncedInts = Ints;
		Component->GetOwner()->ForceNetUpdate();
		OnIntChanged.Broadcast(IntTag, Value);
		return true;
	}

	inline void RestoreInts(
		UActorComponent* Component,
		TArray<FSDQ_NarrativeIntEntry>& Ints,
		TArray<FSDQ_NarrativeIntEntry>& LastSyncedInts,
		const TArray<FSDQ_NarrativeIntEntry>& InInts,
		FSDQOnNarrativeIntChanged& OnIntChanged)
	{
		if (!HasAuthorityOwner(Component)) return;
		Ints = InInts;
		BroadcastIntDiff(Ints, LastSyncedInts, OnIntChanged);
		Component->GetOwner()->ForceNetUpdate();
	}

	inline bool MarkDialoguePlayed(
		UActorComponent* Component,
		TArray<FGuid>& PlayedDialogueGuids,
		const FGuid& DialogueGuid,
		FSDQOnDialogueMemoryChanged& OnMemoryChanged)
	{
		if (!DialogueGuid.IsValid() || !HasAuthorityOwner(Component)) return false;
		if (PlayedDialogueGuids.Contains(DialogueGuid)) return true;

		PlayedDialogueGuids.Add(DialogueGuid);
		Component->GetOwner()->ForceNetUpdate();
		OnMemoryChanged.Broadcast(DialogueGuid);
		return true;
	}

	inline bool RestorePlayedDialogues(
		UActorComponent* Component,
		TArray<FGuid>& PlayedDialogueGuids,
		const TArray<FGuid>& SavedDialogueGuids,
		FSDQOnDialogueMemoryChanged& OnMemoryChanged)
	{
		if (!HasAuthorityOwner(Component)) return false;

		PlayedDialogueGuids.Reset();
		for (const FGuid& DialogueGuid : SavedDialogueGuids)
		{
			if (DialogueGuid.IsValid()) PlayedDialogueGuids.AddUnique(DialogueGuid);
		}
		Component->GetOwner()->ForceNetUpdate();
		OnMemoryChanged.Broadcast(FGuid());
		return true;
	}
}
