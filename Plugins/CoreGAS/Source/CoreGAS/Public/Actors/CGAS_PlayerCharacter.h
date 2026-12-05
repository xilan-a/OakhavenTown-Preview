#pragma once

#include "CoreMinimal.h"
#include "Actors/CGAS_CharacterBase.h"
#include "CGAS_PlayerCharacter.generated.h"

/**
 * Custom base Player Character. ASC and AttributeSet live on the PlayerState.
 */
UCLASS()
class COREGAS_API ACGAS_PlayerCharacter : public ACGAS_CharacterBase
{
	GENERATED_BODY()

public:
	explicit ACGAS_PlayerCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;
	virtual void OnRep_PlayerState() override;

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
};
