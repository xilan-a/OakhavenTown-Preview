// Copyright Cooker. All Rights Reserved.

#include "Solvers/CGAS_StateTreePromotionLibrary.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Components/SGAS_NPCComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Actor.h"

bool UCGAS_StateTreePromotionLibrary::PromoteToFullGAS(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo)
{
	if (!TargetActor) return false;
	const ECGAS_InitResult Result = UCGAS_CharacterInitializer::PromoteSimToFull(TargetActor, ClassInfo);
	return Result == ECGAS_InitResult::Success || Result == ECGAS_InitResult::AlreadyInitialized;
}

bool UCGAS_StateTreePromotionLibrary::DemoteToSimGAS(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo)
{
	if (!TargetActor) return false;
	const ECGAS_InitResult Result = UCGAS_CharacterInitializer::DemoteFullToSim(TargetActor, ClassInfo);
	return Result == ECGAS_InitResult::Success || Result == ECGAS_InitResult::AlreadyInitialized;
}

bool UCGAS_StateTreePromotionLibrary::IsFullGAS(const AActor* TargetActor)
{
	if (!TargetActor) return false;
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(TargetActor);
	if (!ASC) return false;
	const USGAS_NPCComponent* NPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>();
	if (!NPCComp) return true;
	return NPCComp->IsPromotedToFullGAS();
}

bool UCGAS_StateTreePromotionLibrary::IsSimGAS(const AActor* TargetActor)
{
	if (!TargetActor) return false;
	const USGAS_NPCComponent* NPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>();
	if (!NPCComp) return false;
	return !NPCComp->IsPromotedToFullGAS();
}
