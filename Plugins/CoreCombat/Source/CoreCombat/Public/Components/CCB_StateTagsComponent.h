// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "CCB_StateTagsComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCCB_OnStateTagChanged, const FGameplayTag&, Tag, bool, bAdded);

/**
 * Replicated loose tag container serving as the single source of truth for CCB state tags.
 * Provides reference counting and enforces external namespace gating (rejecting external writes to CCB.State.*).
 */
UCLASS(ClassGroup=(CoreCombat), meta=(BlueprintSpawnableComponent))
class CORECOMBAT_API UCCB_StateTagsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCCB_StateTagsComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** External API: Adds a tag with reference counting. Rejects CCB.State.* tags. Server-authoritative. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "CCB|State")
	bool AddExternalTag(const FGameplayTag& Tag, FName SourceId);

	/** External API: Removes a tag decrementing reference count. Server-authoritative. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "CCB|State")
	bool RemoveExternalTag(const FGameplayTag& Tag, FName SourceId);

	/** Internal API: Toggles an internal CCB.State.* tag directly. Server-authoritative. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "CCB|State")
	bool SetInternalStateTag(const FGameplayTag& Tag, bool bActive);

	UFUNCTION(BlueprintPure, Category = "CCB|State")
	bool HasTag(const FGameplayTag& Tag) const;

	UFUNCTION(BlueprintPure, Category = "CCB|State")
	bool HasAllTags(const FGameplayTagContainer& Container) const;

	UFUNCTION(BlueprintPure, Category = "CCB|State")
	bool HasAnyTags(const FGameplayTagContainer& Container) const;

	UFUNCTION(BlueprintPure, Category = "CCB|State")
	bool IsBlockedByTags(const FGameplayTagContainer& BlockTags, FGameplayTag& OutBlockingTag) const;

	UFUNCTION(BlueprintPure, Category = "CCB|State")
	bool MeetsRequiredTags(const FGameplayTagContainer& RequiredTags, FGameplayTag& OutMissingTag) const;

	UFUNCTION(BlueprintPure, Category = "CCB|State")
	const FGameplayTagContainer& GetActiveStateTags() const { return ActiveStateTags; }

	UFUNCTION(BlueprintPure, Category = "CCB|State")
	int32 GetTagRefCount(const FGameplayTag& Tag) const;

	UPROPERTY(BlueprintAssignable, Category = "CCB|State")
	FCCB_OnStateTagChanged OnStateTagChanged;

protected:
	UFUNCTION()
	void OnRep_ActiveStateTags(const FGameplayTagContainer& PrevActiveStateTags);

	UPROPERTY(ReplicatedUsing = OnRep_ActiveStateTags, meta = (Categories = "CCB.State,CoreCombat.State"))
	FGameplayTagContainer ActiveStateTags;

private:
	// Server-only ref counts and per-source ownership counts
	UPROPERTY(Transient, meta = (Categories = "CCB.State,CoreCombat.State"))
	TMap<FGameplayTag, int32> TagRefCounts;

	TMap<FGameplayTag, TMap<FName, int32>> TagSourceRefCounts;
};
