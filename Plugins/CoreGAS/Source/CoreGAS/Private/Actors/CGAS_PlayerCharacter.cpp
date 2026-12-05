#include "Actors/CGAS_PlayerCharacter.h"
#include "Actors/CGAS_PlayerState.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Modules/CGAS_CharacterInitializer.h"

ACGAS_PlayerCharacter::ACGAS_PlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void ACGAS_PlayerCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	// Server-side initialization via unified pipeline
	if (ACGAS_PlayerState* PS = GetPlayerState<ACGAS_PlayerState>())
	{
		UCGAS_CharacterInitializer::InitializePlayer(NewController, PS, this, nullptr, true);
	}
}

void ACGAS_PlayerCharacter::UnPossessed()
{
	// When the controller releases this pawn (death/respawn, vehicle entry, character swap),
	// the ASC stays on the PlayerState but its AvatarActor points to a soon-to-be-stale pawn.
	// Re-point AbilityActorInfo so abilities don't operate on a dangling avatar.
	if (ACGAS_PlayerState* PS = GetPlayerState<ACGAS_PlayerState>())
	{
		if (UAbilitySystemComponent* ASC = PS->GetAbilitySystemComponent())
		{
			if (ASC->GetAvatarActor() == this)
			{
				ASC->InitAbilityActorInfo(PS, nullptr);
			}
		}
	}

	Super::UnPossessed();
}

void ACGAS_PlayerCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();

	// Client-side initialization via unified pipeline
	if (ACGAS_PlayerState* PS = GetPlayerState<ACGAS_PlayerState>())
	{
		UCGAS_CharacterInitializer::InitializePlayer(nullptr, PS, this, nullptr, false);
	}
}

UAbilitySystemComponent* ACGAS_PlayerCharacter::GetAbilitySystemComponent() const
{
	if (ACGAS_PlayerState* PS = GetPlayerState<ACGAS_PlayerState>()) return PS->GetAbilitySystemComponent();
	if (const AController* C = GetController())
	{
		if (ACGAS_PlayerState* PS = C->GetPlayerState<ACGAS_PlayerState>()) return PS->GetAbilitySystemComponent();
	}
	return nullptr;
}
