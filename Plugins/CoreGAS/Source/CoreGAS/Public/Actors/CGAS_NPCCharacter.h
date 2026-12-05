#pragma once

#include "CoreMinimal.h"
#include "Actors/CGAS_CharacterBase.h"
#include "GameplayTagAssetInterface.h"
#include "CGAS_NPCCharacter.generated.h"

class UCGAS_AbilitySystemComponent;
class UCGAS_AttributeSet;
class USGAS_NPCComponent;

/**
 * Custom base NPC Character. ASC and AttributeSet live directly on the Character.
 *
 * Implements IGameplayTagAssetInterface so BehaviorTree decorators / ability
 * predicates can transparently query both:
 *   1. The optional SimGAS bitmap (USGAS_NPCComponent) for Sim.* traits.
 *   2. The ASC's loose / replicated tag set for everything else.
 *
 * The interface is declared on this concrete subclass (not on ACGAS_CharacterBase)
 * so the GASP plugin's player chain — which goes through ACGAS_PlayerCharacter —
 * stays unaffected and doesn't pick up an extra IGameplayTagAssetInterface vtable.
 */
UCLASS()
class COREGAS_API ACGAS_NPCCharacter : public ACGAS_CharacterBase, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	explicit ACGAS_NPCCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void PossessedBy(AController* NewController) override;

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	UCGAS_AttributeSet* GetAttributeSetBase() const;

	// [性能优化] 缓存获取 USGAS_NPCComponent 指针，消除高频线性搜索
	USGAS_NPCComponent* GetSGASComponent() const;

	// IGameplayTagAssetInterface — bitmap-first, ASC-fallback dispatch.
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	virtual bool HasMatchingGameplayTag(FGameplayTag TagToCheck) const override;
	virtual bool HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override;
	virtual bool HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreGAS|组件", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCGAS_AbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY()
	TObjectPtr<UCGAS_AttributeSet> AttributeSetBase;

	// [性能优化] 缓存 USGAS_NPCComponent 指针，消除每帧线性搜索开销
	mutable TWeakObjectPtr<USGAS_NPCComponent> CachedSGASComponent;
};
