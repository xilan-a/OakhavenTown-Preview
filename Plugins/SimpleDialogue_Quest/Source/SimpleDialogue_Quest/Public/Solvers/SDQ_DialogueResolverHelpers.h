// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Types/SDQ_NarrativeTypes.h"

class AActor;
class APlayerState;
class UObject;
class USDQ_PlayerQuestComponent;
class USDQ_WorldQuestComponent;
class UWorld;

namespace SDQ_DialogueResolvers
{
	SIMPLEDIALOGUE_QUEST_API AActor* ResolveContextActor(UObject* ContextObject);
	SIMPLEDIALOGUE_QUEST_API APlayerState* ResolvePlayerState(UObject* ContextObject);
	SIMPLEDIALOGUE_QUEST_API USDQ_PlayerQuestComponent* ResolvePlayerQuestComponent(UObject* ContextObject);
	SIMPLEDIALOGUE_QUEST_API USDQ_PlayerQuestComponent* ResolvePlayerQuestComponent(const FSDQ_NarrativeExecutionContext& Context);
	SIMPLEDIALOGUE_QUEST_API USDQ_WorldQuestComponent* ResolveWorldQuestComponent(const FSDQ_NarrativeExecutionContext& Context);

	SIMPLEDIALOGUE_QUEST_API UObject* ResolveNarrativeInventoryForActor(AActor* Actor, TSet<const AActor*>* Visited = nullptr);
	SIMPLEDIALOGUE_QUEST_API UObject* ResolveNarrativeInventoryFromObject(UObject* Object);

	inline UObject* ResolveInventoryComponentForActor(AActor* Actor) { return ResolveNarrativeInventoryForActor(Actor); }
	inline UObject* ResolveInventoryComponentFromObject(UObject* Object) { return ResolveNarrativeInventoryFromObject(Object); }

	SIMPLEDIALOGUE_QUEST_API UObject* ResolvePrimaryContextObject(const FSDQ_NarrativeExecutionContext& Context);
	SIMPLEDIALOGUE_QUEST_API UWorld* ResolveWorld(const FSDQ_NarrativeExecutionContext& Context);
	SIMPLEDIALOGUE_QUEST_API FSDQ_NarrativeExecutionContext BuildExecutionContextFromObject(UObject* ContextObject);

	SIMPLEDIALOGUE_QUEST_API UObject* ResolveInventoryTarget(const FSDQ_NarrativeExecutionContext& Context, ESDQ_InventoryTarget Target);
	SIMPLEDIALOGUE_QUEST_API UObject* ResolveInventoryTarget(UObject* ContextObject, ESDQ_InventoryTarget Target);

	inline bool HasItem(const UObject* Target, FGameplayTag ItemTag, int32 Quantity) { return ISDQ_NarrativeInventoryInterface::SafeHasItem(Target, ItemTag, Quantity); }
	inline bool AddItem(UObject* Target, FGameplayTag ItemTag, int32 Quantity) { return ISDQ_NarrativeInventoryInterface::SafeAddItem(Target, ItemTag, Quantity); }
	inline bool RemoveItem(UObject* Target, FGameplayTag ItemTag, int32 Quantity) { return ISDQ_NarrativeInventoryInterface::SafeRemoveItem(Target, ItemTag, Quantity); }
	inline bool CanAddItem(const UObject* Target, FGameplayTag ItemTag, int32 Quantity) { return ISDQ_NarrativeInventoryInterface::SafeCanAddItem(Target, ItemTag, Quantity); }
	inline int32 GetItemCount(const UObject* Target, FGameplayTag ItemTag) { return ISDQ_NarrativeInventoryInterface::SafeGetItemCount(Target, ItemTag); }
	inline int64 GetMoney(const UObject* Target) { return ISDQ_NarrativeInventoryInterface::SafeGetMoney(Target); }
	inline bool HasMoney(const UObject* Target, int64 Amount) { return ISDQ_NarrativeInventoryInterface::SafeHasMoney(Target, Amount); }
	inline bool ModifyMoney(UObject* Target, int64 Delta) { return ISDQ_NarrativeInventoryInterface::SafeModifyMoney(Target, Delta); }
}
