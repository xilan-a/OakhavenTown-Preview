// Copyright @Xilan

#include "Types/SDQ_DynamicQuestTypes.h"
#include "Components/SDQ_WorldQuestComponent.h"

void FSDQ_DynamicQuestEntry::PreReplicatedRemove(const FSDQ_DynamicQuestArray& InArraySerializer)
{
	if (!InArraySerializer.OwningComponent) return;
	InArraySerializer.OwningComponent->HandleReplicatedDynamicQuestChanged(DynamicQuestId);
}

void FSDQ_DynamicQuestEntry::PostReplicatedAdd(const FSDQ_DynamicQuestArray& InArraySerializer)
{
	if (!InArraySerializer.OwningComponent) return;
	InArraySerializer.OwningComponent->HandleReplicatedDynamicQuestChanged(DynamicQuestId);
}

void FSDQ_DynamicQuestEntry::PostReplicatedChange(const FSDQ_DynamicQuestArray& InArraySerializer)
{
	if (!InArraySerializer.OwningComponent) return;
	InArraySerializer.OwningComponent->HandleReplicatedDynamicQuestChanged(DynamicQuestId);
}
