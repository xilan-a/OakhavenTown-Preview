#include "Actors/CGAS_PlayerState.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_AttributeSet.h"

ACGAS_PlayerState::ACGAS_PlayerState()
{
	SetNetUpdateFrequency(100.f);
	AbilitySystemComponent = CreateDefaultSubobject<UCGAS_AbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AbilitySystemComponent->SetIsReplicated(true);

	// Mixed mode means we only are replicated the GEs to ourself, not the GEs to simulated proxies.
	AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);
}

UAbilitySystemComponent* ACGAS_PlayerState::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

UCGAS_AttributeSet* ACGAS_PlayerState::GetAttributeSetBase() const
{
	if (AttributeSetBase) return AttributeSetBase;
	if (!AbilitySystemComponent) return nullptr;
	return const_cast<UCGAS_AttributeSet*>(AbilitySystemComponent->GetSet<UCGAS_AttributeSet>());
}
