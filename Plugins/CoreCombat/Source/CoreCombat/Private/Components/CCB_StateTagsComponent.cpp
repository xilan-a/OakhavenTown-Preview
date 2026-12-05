// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/CCB_StateTagsComponent.h"
#include "Net/UnrealNetwork.h"
#include "NativeGameplayTags.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogCCBStateTags, Log, All);

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CCB_State_Root, "CCB.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CoreCombat_State_Root, "CoreCombat.State");

namespace
{
	bool IsProtectedInternalStateTag(const FGameplayTag& Tag)
	{
		return Tag.MatchesTag(TAG_CCB_State_Root) || Tag.MatchesTag(TAG_CoreCombat_State_Root);
	}
}

UCCB_StateTagsComponent::UCCB_StateTagsComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UCCB_StateTagsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UCCB_StateTagsComponent, ActiveStateTags);
}

bool UCCB_StateTagsComponent::AddExternalTag(const FGameplayTag& Tag, FName SourceId)
{
	if (!Tag.IsValid()) return false;
	AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority()) return false;

	// Gating: Prohibit external writes to internal CCB.State.* and CoreCombat.State.* namespaces
	if (IsProtectedInternalStateTag(Tag))
	{
		UE_LOG(LogCCBStateTags, Error, TEXT("[CCB StateTags] External callers cannot add internal: Rejected external write to protected state tag %s from source %s"),
			*Tag.ToString(), *SourceId.ToString());
		return false;
	}

	int32& RefCount = TagRefCounts.FindOrAdd(Tag, 0);
	RefCount++;
	TagSourceRefCounts.FindOrAdd(Tag).FindOrAdd(SourceId, 0)++;

	if (RefCount == 1)
	{
		ActiveStateTags.AddTag(Tag);
		OnStateTagChanged.Broadcast(Tag, true);
		if (Owner) Owner->ForceNetUpdate();
	}

	return true;
}

bool UCCB_StateTagsComponent::RemoveExternalTag(const FGameplayTag& Tag, FName SourceId)
{
	if (!Tag.IsValid()) return false;
	AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority()) return false;

	// Gating: External callers must never remove internal CCB.State.* / CoreCombat.State.* tags
	if (IsProtectedInternalStateTag(Tag))
	{
		UE_LOG(LogCCBStateTags, Error, TEXT("[CCB StateTags] External callers cannot remove internal: Rejected external removal of protected state tag %s from source %s"),
			*Tag.ToString(), *SourceId.ToString());
		return false;
	}

	int32* FoundRef = TagRefCounts.Find(Tag);
	if (!FoundRef || *FoundRef <= 0) return false;

	TMap<FName, int32>* SourceMap = TagSourceRefCounts.Find(Tag);
	int32* SourceCount = SourceMap ? SourceMap->Find(SourceId) : nullptr;
	if (!SourceCount || *SourceCount <= 0) return false;

	(*SourceCount)--;
	if (*SourceCount <= 0)
	{
		SourceMap->Remove(SourceId);
		if (SourceMap->IsEmpty()) TagSourceRefCounts.Remove(Tag);
	}

	(*FoundRef)--;
	if (*FoundRef <= 0)
	{
		TagRefCounts.Remove(Tag);
		TagSourceRefCounts.Remove(Tag);
		ActiveStateTags.RemoveTag(Tag);
		OnStateTagChanged.Broadcast(Tag, false);
		if (Owner) Owner->ForceNetUpdate();
	}

	return true;
}

bool UCCB_StateTagsComponent::SetInternalStateTag(const FGameplayTag& Tag, bool bActive)
{
	if (!Tag.IsValid()) return false;
	AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority()) return false;

	const bool bCurrentlyHas = ActiveStateTags.HasTagExact(Tag);
	if (bCurrentlyHas == bActive) return true;

	if (bActive)
	{
		ActiveStateTags.AddTag(Tag);
		TagRefCounts.FindOrAdd(Tag, 1);
		OnStateTagChanged.Broadcast(Tag, true);
	}
	else
	{
		ActiveStateTags.RemoveTag(Tag);
		TagRefCounts.Remove(Tag);
		TagSourceRefCounts.Remove(Tag);
		OnStateTagChanged.Broadcast(Tag, false);
	}

	if (Owner) Owner->ForceNetUpdate();
	return true;
}

bool UCCB_StateTagsComponent::HasTag(const FGameplayTag& Tag) const
{
	return ActiveStateTags.HasTag(Tag);
}

bool UCCB_StateTagsComponent::HasAllTags(const FGameplayTagContainer& Container) const
{
	return ActiveStateTags.HasAll(Container);
}

bool UCCB_StateTagsComponent::HasAnyTags(const FGameplayTagContainer& Container) const
{
	return ActiveStateTags.HasAny(Container);
}

bool UCCB_StateTagsComponent::IsBlockedByTags(const FGameplayTagContainer& BlockTags, FGameplayTag& OutBlockingTag) const
{
	for (const FGameplayTag& Tag : BlockTags)
	{
		if (ActiveStateTags.HasTag(Tag))
		{
			OutBlockingTag = Tag;
			return true;
		}
	}
	return false;
}

bool UCCB_StateTagsComponent::MeetsRequiredTags(const FGameplayTagContainer& RequiredTags, FGameplayTag& OutMissingTag) const
{
	for (const FGameplayTag& Tag : RequiredTags)
	{
		if (!ActiveStateTags.HasTag(Tag))
		{
			OutMissingTag = Tag;
			return false;
		}
	}
	return true;
}

int32 UCCB_StateTagsComponent::GetTagRefCount(const FGameplayTag& Tag) const
{
	const int32* Found = TagRefCounts.Find(Tag);
	return Found ? *Found : 0;
}

void UCCB_StateTagsComponent::OnRep_ActiveStateTags(const FGameplayTagContainer& PrevActiveStateTags)
{
	// Notify additions
	for (const FGameplayTag& Tag : ActiveStateTags)
	{
		if (!PrevActiveStateTags.HasTagExact(Tag))
		{
			OnStateTagChanged.Broadcast(Tag, true);
		}
	}

	// Notify removals
	for (const FGameplayTag& Tag : PrevActiveStateTags)
	{
		if (!ActiveStateTags.HasTagExact(Tag))
		{
			OnStateTagChanged.Broadcast(Tag, false);
		}
	}
}
