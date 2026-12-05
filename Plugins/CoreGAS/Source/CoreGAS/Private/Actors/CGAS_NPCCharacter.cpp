#include "Actors/CGAS_NPCCharacter.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_TagRegistry.h"

ACGAS_NPCCharacter::ACGAS_NPCCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AbilitySystemComponent = CreateDefaultSubobject<UCGAS_AbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AbilitySystemComponent->SetIsReplicated(true);

	// Minimal Mode means we only replicate Gameplay Cues to clients, no Gameplay Effects.
	AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);
}

void ACGAS_NPCCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
	}
}

void ACGAS_NPCCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (!AbilitySystemComponent) return;

	// UE 5.9 UAbilitySystemComponent::OnRegister() already allocates an empty AbilityActorInfo,
	// so we must validate OwnerActor/AvatarActor instead of AbilityActorInfo.IsValid() alone.
	// Clients never execute PossessedBy() and therefore always require BeginPlay initialization.
	const bool bHasValidActorInfo = AbilitySystemComponent->AbilityActorInfo.IsValid()
		&& AbilitySystemComponent->AbilityActorInfo->OwnerActor.IsValid()
		&& AbilitySystemComponent->AbilityActorInfo->AvatarActor.IsValid();

	if (!HasAuthority())
	{
		if (!bHasValidActorInfo
			|| AbilitySystemComponent->AbilityActorInfo->OwnerActor.Get() != this
			|| AbilitySystemComponent->AbilityActorInfo->AvatarActor.Get() != this)
		{
			AbilitySystemComponent->InitAbilityActorInfo(this, this);
		}
	}
	else if (!Controller && !bHasValidActorInfo)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
	}
}

UAbilitySystemComponent* ACGAS_NPCCharacter::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

UCGAS_AttributeSet* ACGAS_NPCCharacter::GetAttributeSetBase() const
{
	if (AttributeSetBase) return AttributeSetBase;
	if (!AbilitySystemComponent) return nullptr;
	return const_cast<UCGAS_AttributeSet*>(AbilitySystemComponent->GetSet<UCGAS_AttributeSet>());
}

USGAS_NPCComponent* ACGAS_NPCCharacter::GetSGASComponent() const
{
	if (!CachedSGASComponent.IsValid())
	{
		CachedSGASComponent = FindComponentByClass<USGAS_NPCComponent>();
	}
	return CachedSGASComponent.Get();
}

void ACGAS_NPCCharacter::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.Reset();

	// SimGAS bitmap (if any).
	if (USGAS_NPCComponent* Comp = GetSGASComponent())
	{
		FGameplayTagContainer BitmapTags;
		Comp->GetOwnedTagsContainer(BitmapTags);
		TagContainer.AppendTags(BitmapTags);
	}

	// Plus ASC's loose / replicated tags.
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		FGameplayTagContainer ASCTags;
		ASC->GetOwnedGameplayTags(ASCTags);
		TagContainer.AppendTags(ASCTags);
	}
}

bool ACGAS_NPCCharacter::HasMatchingGameplayTag(FGameplayTag TagToCheck) const
{
	if (!TagToCheck.IsValid()) return false;

	// Hierarchical bitmap-first lookup via PrecomputedParentMasks (CGAS-P1-17).
	if (const USGAS_NPCComponent* Comp = GetSGASComponent())
	{
		if (Comp->TagRegistry)
		{
			const FSGAS_TagMask HierarchyMask = Comp->TagRegistry->GetMaskForTagOrParent(TagToCheck);
			if (!HierarchyMask.IsEmpty() && Comp->GetActiveSimTags().HasAny(HierarchyMask)) return true;
		}
		else if (Comp->HasTag(TagToCheck))
		{
			return true;
		}
	}

	if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		return ASC->HasMatchingGameplayTag(TagToCheck);
	}

	return false;
}

bool ACGAS_NPCCharacter::HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	for (const FGameplayTag& Tag : TagContainer)
	{
		if (!HasMatchingGameplayTag(Tag)) return false;
	}
	return true;
}

bool ACGAS_NPCCharacter::HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	for (const FGameplayTag& Tag : TagContainer)
	{
		if (HasMatchingGameplayTag(Tag)) return true;
	}
	return false;
}
