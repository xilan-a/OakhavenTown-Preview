#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "AbilitySystemInterface.h"
#include "CGAS_PlayerState.generated.h"

class UCGAS_AbilitySystemComponent;
class UCGAS_AttributeSet;

/**
 * Custom base PlayerState for GAS
 */
UCLASS()
class COREGAS_API ACGAS_PlayerState : public APlayerState, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	ACGAS_PlayerState();

	// Implement IAbilitySystemInterface
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	UCGAS_AttributeSet* GetAttributeSetBase() const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreGAS|组件", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCGAS_AbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY()
	TObjectPtr<UCGAS_AttributeSet> AttributeSetBase;
};
